"""Offline image checks and the isolated PlatformIO worker for this board."""
from dataclasses import dataclass
from datetime import datetime
from hashlib import md5, sha256
from io import BytesIO
import json
import os
from pathlib import Path
import re
import struct
import sys
from types import SimpleNamespace
from zipfile import ZipFile, ZIP_DEFLATED
from zlib import crc32

APP = 0x10000
LIMIT = 0x400000
SECTOR = 0x1000
PARTITIONS = 0x8000
NVS = 0x9000
OTA_DATA = 0xE000
SLOTS = (0x410000, 0x810000)
OTA_VERSION = (0, 5, 0, 0, 0)
ERASED = b"\xff" * SECTOR
PROJECT = b"mlx90642_es3x28p"
VERSION = r"(\d+)\.(\d+)\.(\d+)(?:-(alpha|beta)(\d+))?"


def entry(kind, subtype, offset, size, name):
    return struct.pack("<HBBII16sI", 0x50AA, kind, subtype, offset, size, name, 0)


def table(entries):
    return entries + b"\xeb\xeb" + b"\xff" * 14 + md5(entries).digest()


NVS_ENTRY = entry(1, 2, NVS, OTA_DATA-NVS, b"nvs")
FACTORY_ENTRY = entry(0, 0, APP, LIMIT, b"factory")
TABLE = table(NVS_ENTRY + FACTORY_ENTRY)
OTA_TABLE = table(NVS_ENTRY + entry(1, 0, OTA_DATA, 2*SECTOR, b"otadata") + FACTORY_ENTRY +
                  entry(0, 0x10, SLOTS[0], LIMIT, b"ota_0") + entry(0, 0x11, SLOTS[1], LIMIT, b"ota_1"))


def require(ok, message):
    if not ok:
        raise ValueError(message)


def version_key(version):
    match = re.fullmatch(VERSION, version)
    require(match, "固件版本格式无法识别。")
    major, minor, patch, stage, number = match.groups()
    return int(major), int(minor), int(patch), {None: 2, "beta": 1, "alpha": 0}[stage], int(number or 0)


def latest(folder):
    """Prefer the USB package, then the app image, at the highest release version."""
    candidates = []
    for mask, priority in (("mlx90642-es3x28p-v*-usb.zip", 1),
                           ("platformio/v*/mlx90642-es3x28p-v*-app.bin", 0)):
        for path in folder.glob(mask):
            v = path.name.split("-v", 1)[1].rsplit("-", 1)[0]
            if re.fullmatch(VERSION, v):
                candidates.append((version_key(v), priority, path))
    return max(candidates)[2] if candidates else None


def app_version(data):
    require(len(data) >= 112 and data[32:36] == b"\x32\x54\xcd\xab" and
            data[80:112].split(b"\0")[0] == PROJECT, "未识别到本项目的热像仪应用。")
    v = data[48:80].split(b"\0")[0].decode("ascii", "replace")
    require(version_key(v) >= (0, 2, 0, 0, 0), "旧版分区不兼容，不能仅升级应用。")
    return v


def check_image(data, exact=True):
    require(len(data) >= 56 and data[0] == 0xE9 and 1 <= data[1] <= 16
            and data[3] >> 4 == 4 and data[12:14] == b"\x09\x00" and data[23] == 1,
            "镜像头不匹配，需要 ESP32-S3、16 MB 的带摘要镜像。")
    pos = 24
    for _ in range(data[1]):
        require(pos + 8 <= len(data), "镜像段头不完整。")
        pos += 8 + struct.unpack_from("<I", data, pos + 4)[0]
    end = (pos + 16) & ~15  # ESP image checksum ends on a 16-byte boundary
    require(end + 32 <= len(data) and (not exact or end + 32 == len(data)), "镜像长度异常。")
    require(sha256(data[:end]).digest() == data[end:end + 32], "镜像内部 SHA-256 校验失败。")


def check_prefix(data):
    require(len(data) >= APP and data[PARTITIONS:NVS] == TABLE.ljust(SECTOR, b"\xff"),
            "分区与热像仪不一致，已阻止写入。")
    check_image(data[:PARTITIONS], exact=False)


def check_manifest(manifest, name, data):
    hashes = [line.split()[0] for line in manifest.decode("ascii").splitlines()
              if len(line.split()) == 2 and line.split()[1] == name]
    require(hashes == [sha256(data).hexdigest()], "文件与 SHA256SUMS 不一致，或清单缺少此文件。")


@dataclass(frozen=True)
class Image:
    version: str
    app: bytes
    kind: str
    manifest: bool
    bootloader: bytes = b""
    partitions: bytes = b""

    @property
    def digest(self):
        return sha256(self.app).hexdigest()

    @property
    def fingerprint(self):
        if not self.bootloader:
            return self.digest
        return sha256(self.bootloader + self.partitions + self.app).hexdigest()


def read_ota_bundle(read, version):
    base = f"mlx90642-es3x28p-v{version}"
    files = {}
    hashes = read("SHA256SUMS",8192)
    for kind, limit in (("bootloader",PARTITIONS), ("partitions",SECTOR), ("app",LIMIT)):
        name = f"{base}-{kind}.bin"
        files[kind] = read(name,limit)
        check_manifest(hashes,name,files[kind])
    check_image(files["bootloader"])
    require(files["partitions"] and files["partitions"].ljust(SECTOR,b"\xff")==OTA_TABLE.ljust(SECTOR,b"\xff"),
            "OTA 包的分区与热像仪不一致。")
    app = files["app"]
    check_image(app)
    require(app_version(app)==version, "应用版本与固件包不符。")
    require(b"MLX_RD_OTA_OFFLINE_TEST" not in app, "离线测试镜像不能写入实机。")
    return Image(version,app,"OTA USB 固件包",True,files["bootloader"],files["partitions"])


def load_image(path):
    path = Path(path)
    if path.is_dir():
        def read(name, limit):
            item = path/name
            require(item.is_file() and item.stat().st_size<=limit,"固件包缺少必需文件或大小异常。")
            return item.read_bytes()

        version = read("VERSION.txt",64).decode("ascii").strip()
        require(version_key(version)>=OTA_VERSION,"目录模式仅支持分段 OTA USB 包。")
        return read_ota_bundle(read,version)
    size = path.stat().st_size
    require(0 < size <= 12 * 1024 * 1024, "文件为空或过大。")
    suffix = path.suffix.lower()
    expected = None
    if suffix == ".zip":
        with ZipFile(path) as z:
            names = z.namelist()
            bins = [n for n in names if n.lower().endswith(".bin")]
            require(len(names) <= 32 and len(names) == len(set(names)), "USB 固件包包含重复或额外文件。")

            def read(name, limit):
                require(name in names and z.getinfo(name).file_size <= limit, "固件包缺少必需文件或大小异常。")
                return z.read(name)

            expected = read("VERSION.txt", 64).decode("ascii").strip()
            if version_key(expected)>=OTA_VERSION:
                require(set(bins)=={f"mlx90642-es3x28p-v{expected}-{part}.bin" for part in
                                   ("bootloader","partitions","app")}, "OTA USB 包应包含三个分段镜像。")
                return read_ota_bundle(read,expected)
            require(len(bins)==1,"旧 USB 包内应只有一个完整镜像。")
            require(bins[0] == f"mlx90642-es3x28p-v{expected}-full.bin", "固件包内版本与镜像名不一致。")
            data = read(bins[0], APP + LIMIT)
            check_manifest(read("SHA256SUMS", 8192), bins[0], data)
            manifest = True
    else:
        require(suffix == ".bin" and size <= APP + LIMIT, "请选择 USB ZIP 包或项目 BIN 镜像。")
        data = path.read_bytes()
        sums = path.with_name("SHA256SUMS")
        manifest = sums.is_file()
        if manifest:
            require(sums.stat().st_size <= 65536, "校验清单过大。")
            check_manifest(sums.read_bytes(), path.name, data)
    full = data[32:36] != b"\x32\x54\xcd\xab"
    if full:
        check_prefix(data)
        data = data[APP:]
    require(expected is None or full, "USB 包内不是完整镜像。")
    require(len(data) <= LIMIT, "应用超过 4 MiB 分区容量。")
    check_image(data)
    version = app_version(data)
    require(expected is None or expected == version, "应用版本与固件包不符。")
    require(version_key(version)<OTA_VERSION,"此版本请使用包含引导和分区表的 OTA USB 包。")
    return Image(version, data, "USB 固件包" if expected else ("完整镜像" if full else "应用镜像"), manifest)


def platformio():
    return Path(os.environ.get("PLATFORMIO_CORE_DIR") or Path.home() / ".platformio")


def load_tool():
    tool = platformio() / "packages" / "tool-esptoolpy"
    sys.path[:0] = [str(tool), str(tool / "_contrib")]
    import esptool
    from esptool.targets.esp32s3 import ESP32S3ROM
    require(esptool.__version__.startswith("4.9."), f"需要 esptool 4.9.x，当前为 {esptool.__version__}。")
    return esptool, ESP32S3ROM


def devices():
    from serial.tools.list_ports import comports
    return [(p.device, p.serial_number or "") for p in sorted(comports())
            if (p.vid, p.pid) == (0x303A, 0x1001) and re.fullmatch(r"COM[1-9]\d*", p.device)]


def emit(event, **values):
    # esptool can leave partial lines such as connection dots on stdout.
    print("\n@@" + json.dumps(dict(event=event, **values)), flush=True)


def step(percent, text):
    emit("progress", percent=percent, text=text)


def read_flash(esp, address, size):
    data = esp.read_flash(address,size)
    require(len(data)==size,"设备回读不完整。请保持 USB 连接后重试。")
    return data


def installed_app(esp, address):
    first = read_flash(esp,address,SECTOR)
    require(first[0]==0xe9 and 1<=first[1]<=16,"该分区中没有可识别的应用。")
    pos = 24
    for _ in range(first[1]):
        require(pos+8<=LIMIT,"板上应用段超出分区。")
        header = first[pos:pos+8] if pos+8<=len(first) else read_flash(esp,address+pos,8)
        pos += 8 + struct.unpack_from("<I",header,4)[0]
    length = ((pos+16)&~15)+32
    require(length<=LIMIT,"板上应用大于可用分区。")
    app = first[:length] if length<=SECTOR else read_flash(esp,address,length)
    check_image(app)
    app_version(app)
    return app


def ota_record(sequence):
    return struct.pack("<I20sII",sequence,b"\xff"*20,0,crc32(struct.pack("<I",sequence),0xffffffff))


def selected_ota(prefix):
    entries = []
    for sector in range(2):
        seq, _, state, checksum = struct.unpack_from("<I20sII",prefix,OTA_DATA+sector*SECTOR)
        if (0<seq<0xffffffff and state in (0,1,2,0xffffffff) and
                checksum==crc32(struct.pack("<I",seq),0xffffffff)):
            entries.append((seq,sector))
    return max(entries,default=(0,1))


def layout(prefix):
    raw = prefix[PARTITIONS:NVS]
    if raw==TABLE.ljust(SECTOR,b"\xff"):
        return "legacy"
    if raw==OTA_TABLE.ljust(SECTOR,b"\xff"):
        return "ota"
    return None


def write_verified(esp, tool, offset, data, label):
    end = offset + (len(data)+SECTOR-1)//SECTOR*SECTOR
    require(offset%SECTOR==0 and data and end<=0x1000000 and (end<=NVS or offset>=OTA_DATA),
            "写入或擦除范围触及设备设置区。")
    if data==read_flash(esp,offset,len(data)):
        return
    stream = BytesIO(data)
    stream.name = label+".bin"
    args = SimpleNamespace(addr_filename=[(offset,stream)],chip="esp32s3",
                           flash_mode="keep",flash_size="keep",flash_freq="keep",
                           no_stub=False,compress=True,no_compress=False,force=False,
                           erase_all=False,encrypt=False,encrypt_files=None)
    tool.write_flash(esp,args)
    require(data==read_flash(esp,offset,len(data)),f"{label} 回读不一致，请用同一个包重试。")


def backup_dir():
    local = Path(os.environ.get("LOCALAPPDATA") or Path.home())
    return local/"MLX-Flasher"/"backups"


def backup_data(path, identity, prefix, factory, active):
    files = {"prefix.bin":prefix,"factory.bin":factory,"active.bin":active}
    metadata = dict(identity=identity, hashes={name:sha256(data).hexdigest() for name,data in files.items()})
    temp = path.with_suffix(".tmp")
    path.parent.mkdir(exist_ok=True,parents=True)
    with ZipFile(temp,"w",compression=ZIP_DEFLATED) as archive:
        archive.writestr("identity.json",json.dumps(metadata))
        for name,data in files.items():
            archive.writestr(name,data)
    require(read_backup(temp,identity)==(prefix,factory,active),"迁移备份回读不一致，未开始写入。")
    os.replace(temp,path)


def read_backup(path, identity):
    with ZipFile(path) as archive:
        metadata = json.loads(archive.read("identity.json"))
        require(metadata["identity"]==identity,"迁移备份与本设备或升级包不一致。")
        names = ("prefix.bin","factory.bin","active.bin")
        for name, maximum in zip(names,(APP,LIMIT,LIMIT)):
            require(archive.getinfo(name).file_size<=maximum,"迁移备份尺寸异常。")
        prefix,factory,active = data = tuple(archive.read(name) for name in names)
        require(len(prefix)==APP and all(sha256(value).hexdigest()==metadata["hashes"][name]
                for name,value in zip(names,data)),"迁移备份校验失败。")
    require(layout(prefix) is not None,"迁移备份中的分区不兼容。")
    check_image(prefix[:PARTITIONS],exact=False)
    check_image(factory)
    app_version(factory)
    if active:
        check_image(active)
        app_version(active)
    return data


def complete_backup(path):
    stamp=datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    target=path.with_name(stamp+"-"+path.name.removeprefix("pending-"))
    path.rename(target)
    print(f"升级前备份 {target}")


def ota_usb(esp, tool, image, backups):
    mac = bytes(esp.read_mac()).hex()
    require(len(mac)==12 and mac not in ("0"*12,"f"*12),"无法确认板卡 MAC，已阻止写入。")
    identity = {"mac":mac,"package":image.fingerprint}
    pending = backups/mac/f"pending-{image.fingerprint}.zip"
    step(7,"正在核对设备、应用和设置区")
    current = read_flash(esp,0,APP)
    if pending.is_file():
        before,factory,active = read_backup(pending,identity)
        if current[NVS:OTA_DATA]!=before[NVS:OTA_DATA] and layout(current) is not None:
            # The owner may have changed settings after the previous boot.
            # A fully recognizable current layout can start a new backup.
            check_image(current[:PARTITIONS],exact=False)
            complete_backup(pending)
        else:
            require(current[NVS:OTA_DATA]==before[NVS:OTA_DATA],
                    "设置区与中断前的备份不一致，无法安全继续。")
            require(read_flash(esp,APP,len(factory))==factory,"工厂应用与中断前的备份不一致。")
            old_seq,_=selected_ota(before) if layout(before)=="ota" else (0,1)
            if active:
                require(old_seq and read_flash(esp,SLOTS[(old_seq-1)%2],len(active))==active,
                        "原运行应用与中断前的备份不一致。")
            print("已核对中断前的备份，继续相同的写入计划。")
    if not pending.is_file():
        before=current
        require(layout(before) is not None,"无法识别旧版或 OTA 分区，已阻止写入。")
        check_image(before[:PARTITIONS],exact=False)
        factory=installed_app(esp,APP)
        old_seq,_=selected_ota(before) if layout(before)=="ota" else (0,1)
        active=b""
        if old_seq:
            try:
                active=installed_app(esp,SLOTS[(old_seq-1)%2])
            except ValueError:
                print("所选 OTA 槽无法校验，保留该槽和已核对的工厂应用。")
        if active==image.app:
            step(98,"设备已选中相同镜像")
            return
        backup_data(pending,identity,before,factory,active)
    legacy=layout(before)=="legacy"
    seq,sector=selected_ota(before) if not legacy else (0,1)
    next_seq=seq+1
    require(next_seq<0xffffffff,"OTA 启动序号已达到上限。")
    slot=SLOTS[(next_seq-1)%2]
    selector=OTA_DATA+(1-sector)*SECTOR
    esp.WRITE_FLASH_ATTEMPTS=1
    step(19,"正在写入并回读目标 OTA 槽")
    write_verified(esp,tool,slot,image.app,"OTA 应用")
    if legacy:
        step(55,"正在写入带回滚的引导和分区表")
        write_verified(esp,tool,0,image.bootloader,"引导程序")
        if layout(current)!="ota":
            for offset in (OTA_DATA,OTA_DATA+SECTOR):
                write_verified(esp,tool,offset,ERASED,"初始化 OTA 选择区")
        write_verified(esp,tool,PARTITIONS,image.partitions.ljust(SECTOR,b"\xff"),"分区表")

    def verify_preserved(prefix):
        require(layout(prefix)=="ota","OTA 分区表回读失败。")
        expected_boot=image.bootloader if legacy else before[:PARTITIONS]
        require(prefix[:len(expected_boot)]==expected_boot,"引导程序回读失败。")
        require(prefix[NVS:OTA_DATA]==before[NVS:OTA_DATA],"设置区与升级前不同。")
        require(read_flash(esp,APP,len(factory))==factory,"工厂应用与升级前不同。")
        if active:
            require(read_flash(esp,SLOTS[(seq-1)%2],len(active))==active,"原运行应用与升级前不同。")
        keep=OTA_DATA+sector*SECTOR
        expected_selector=ERASED if legacy else before[keep:keep+SECTOR]
        require(prefix[keep:keep+SECTOR]==expected_selector,"备用 OTA 选择扇区发生了变化。")

    step(79,"正在核对保留区和回退应用")
    verify_preserved(read_flash(esp,0,APP))
    step(91,"正在设置首次启动自检")
    write_verified(esp,tool,selector,ota_record(next_seq).ljust(SECTOR,b"\xff"),"OTA 启动选择")
    after=read_flash(esp,0,APP)
    require(selected_ota(after)==(next_seq,1-sector),"启动选择未指向新应用。")
    verify_preserved(after)
    complete_backup(pending)
    step(98,"设置区和回退应用回读一致，正在重启")


def update(esp, tool, image, backups=None):
    require(tool.detect_flash_size(esp) == "16MB", "Flash 容量不是 16 MB，已阻止写入。")
    esp.flash_set_parameters(16 * 1024 * 1024)
    if image.bootloader:
        ota_usb(esp,tool,image,Path(backups) if backups is not None else backup_dir())
        return
    step(10, "正在核对分区和原有固件")
    before = esp.read_flash(0, APP + 112)
    check_prefix(before)
    require(len(before) == APP + 112, "设备分区读取不完整。")
    old = app_version(before[APP:])
    print(f"板上 v{old} → v{image.version}  |  仅更新应用 0x10000")
    stream = BytesIO(image.app)
    stream.name = "application.bin"
    args = SimpleNamespace(addr_filename=[(APP, stream)], chip="esp32s3",
                           flash_mode="keep", flash_size="keep", flash_freq="keep",
                           no_stub=False, compress=True, no_compress=False,
                           force=False, erase_all=False, encrypt=False, encrypt_files=None)
    # A disconnected port must go through device and layout checks again.
    esp.WRITE_FLASH_ATTEMPTS = 1
    step(18, "正在写入应用，请勿断开 USB")
    tool.write_flash(esp, args)
    step(72, "正在回读应用和设置区")
    total = APP + len(image.app)
    last = 72

    def progress(done, length):
        nonlocal last
        percent = 72 + int(25 * done / length)
        if percent > last:
            last = percent
            step(percent, "正在回读应用和设置区")

    after = esp.read_flash(0, total, progress)
    require(after[:APP] == before[:APP], "引导、分区或设置区与升级前不同，请检查设备。")
    require(after[APP:] == image.app, "应用回读不一致，请保持连接并重试。")
    step(98, "回读一致，正在重启设备")


def flash(port, serial, baud, path, digest):
    image = load_image(path)
    require(image.fingerprint == digest, "固件已变更，请重新选择。")
    require(baud in (115200, 460800), "波特率不受支持。")
    tool, rom = load_tool()
    require((port, serial) in devices(), "设备已变更，请刷新后重新选择。")
    step(3, f"正在连接 {port}")
    with rom(port, 115200) as chip:
        chip.connect(warnings=False)
        require(not chip.secure_download_mode and chip.get_chip_id() == 9, "无法确认普通 ESP32-S3 芯片。")
        require(not chip.get_secure_boot_enabled() and not chip.get_flash_encryption_enabled(),
                "不支持已启用安全启动或 Flash 加密的设备。")
        esp = chip.run_stub()
        if baud != 115200:
            esp.change_baud(baud)
        update(esp, tool, image)
        try:
            esp.hard_reset()
        except Exception as exc:
            raise RuntimeError("应用和设置区已核对，但自动重启失败。请重新连接 USB 并检查屏幕。") from exc
    emit("success", version=image.version)


def main(args):
    if args == ["check"]:
        tool, _ = load_tool()
        import serial
        emit("tool", version=tool.__version__, serial=serial.__version__)
    elif args == ["ports"]:
        emit("ports", items=devices())
    elif len(args) == 6 and args[0] == "write":
        flash(args[1], args[2], int(args[3]), args[4], args[5])
    elif len(args)==4 and args[0]=="cli":
        port, baud, path = args[1:]
        matches=[serial for device,serial in devices() if device==port]
        require(len(matches)==1,"未找到此端口上的 USB Serial/JTAG 设备。")
        flash(port,matches[0],int(baud),path,load_image(path).fingerprint)
    else:
        raise ValueError("未知操作。")


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except Exception as exc:
        emit("error", text=str(exc) or type(exc).__name__)
        sys.exit(1)
