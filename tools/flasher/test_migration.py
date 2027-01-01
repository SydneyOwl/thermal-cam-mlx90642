"""Exercise dual-slot USB upgrades against the esptool worker and simulated flash."""
from contextlib import redirect_stdout
from hashlib import sha256
from io import StringIO
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

import upgrade as u
from test_upgrade import MemoryBoard
from fixtures import APP, FULL, BOOT


def image_end(image):
    pos=24
    for _ in range(image[1]):
        pos+=8+struct.unpack_from("<I",image,pos+4)[0]
    return (pos+16)&~15


def artifact(version):
    app=bytearray(APP)
    app[48:80]=version.encode().ljust(32,b"\x00")
    end=image_end(app)
    check=0xef
    pos=24
    for _ in range(app[1]):
        length=struct.unpack_from("<I",app,pos+4)[0]
        pos+=8
        for byte in app[pos:pos+length]:
            check^=byte
        pos+=length
    app[end-1]=check
    app[end:]=sha256(app[:end]).digest()
    boot=BOOT
    return u.Image(version,bytes(app),"USB",True,boot,u.OTA_TABLE.ljust(0xc00,b"\xff"))


class Board(MemoryBoard):
    interrupt=None
    alter_settings=False

    def __init__(self):
        full=FULL
        self.memory=bytearray(b"\xff")*0x1000000
        self.memory[:len(full)]=full
        self.memory[u.NVS:u.OTA_DATA]=b"touch1-view2----"*1280
        self.writes=[]

    def read_mac(self):
        return (0,1,2,3,4,5)

    def flash_defl_begin(self,size,compressed,address):
        self.address=address
        erase=(size+u.SECTOR-1)//u.SECTOR*u.SECTOR
        self.memory[address:address+erase]=b"\xff"*erase
        return super().flash_defl_begin(size,compressed,address)

    def flash_defl_block(self,block,seq,timeout):
        if self.address==self.interrupt:
            self.interrupt=None
            data=self.z.decompress(block)
            part=min(len(data)//2,24)
            self.memory[self.pos:self.pos+part]=data[:part]
            raise OSError("simulated interrupted write")
        super().flash_defl_block(block,seq,timeout)

    def flash_defl_finish(self,reboot):
        super().flash_defl_finish(reboot)
        if self.alter_settings:
            self.alter_settings=False
            self.memory[u.NVS]^=1


class MigrationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tool,_=u.load_tool()
        cls.first=artifact("0.1.0")
        cls.next=artifact("0.1.1")

    def setUp(self):
        folder=TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.backups=Path(folder.name)
        output=redirect_stdout(StringIO())
        output.__enter__()
        self.addCleanup(output.__exit__,None,None,None)

    def update(self,board,image):
        u.update(board,self.tool,image,self.backups)

    def check_board(self,board,settings,factory,sequence,image):
        self.assertEqual(u.layout(board.memory[:u.APP]),"ota")
        self.assertEqual(u.selected_ota(board.memory[:u.APP])[0],sequence)
        slot=u.SLOTS[(sequence-1)%2]
        self.assertEqual(board.memory[slot:slot+len(image.app)],image.app)
        self.assertEqual(board.memory[u.NVS:u.OTA_DATA],settings)
        self.assertEqual(board.memory[u.APP:u.APP+len(factory)],factory)
        for offset, size in board.writes:
            end=offset+(size+u.SECTOR-1)//u.SECTOR*u.SECTOR
            self.assertTrue(end<=u.NVS or offset>=u.OTA_DATA)
        self.assertFalse(list(self.backups.glob("*/pending-*.zip")))

    def test_first_then_update_inactive_slot(self):
        board=Board()
        settings=board.memory[u.NVS:u.OTA_DATA]
        factory=u.installed_app(board,u.APP)
        self.update(board,self.first)
        self.check_board(board,settings,factory,1,self.first)
        first_selector=board.memory[u.OTA_DATA:u.OTA_DATA+u.SECTOR]
        baseline=len(board.writes)
        self.update(board,self.next)
        self.check_board(board,settings,factory,2,self.next)
        self.assertEqual(board.memory[u.OTA_DATA:u.OTA_DATA+u.SECTOR],first_selector)
        self.assertEqual(board.memory[u.SLOTS[0]:u.SLOTS[0]+len(self.first.app)],self.first.app)
        self.assertEqual([offset for offset,_ in board.writes[baseline:]],[u.SLOTS[1],u.OTA_DATA+u.SECTOR])
        self.assertEqual(len(list(self.backups.glob("*/*.zip"))),2)

    def test_restart_same_bundle_after_interrupted_writes(self):
        for offset in (u.SLOTS[0],u.OTA_DATA):
            with self.subTest(offset=offset):
                board=Board()
                settings=board.memory[u.NVS:u.OTA_DATA]
                factory=u.installed_app(board,u.APP)
                board.interrupt=offset
                with self.assertRaises(OSError):
                    self.update(board,self.first)
                self.assertEqual(board.memory[u.NVS:u.OTA_DATA],settings)
                self.assertTrue(list(self.backups.glob("*/pending-*.zip")))
                self.update(board,self.first)
                self.check_board(board,settings,factory,1,self.first)

    def test_preserve_selection_on_readback_failure(self):
        board=Board()
        board.alter_settings=True
        with self.assertRaisesRegex(ValueError,"设置区"):
            self.update(board,self.first)
        self.assertEqual(u.selected_ota(board.memory[:u.APP])[0],0)
    def test_wrong_board_stops_before_writing(self):
        for address in (0, u.PARTITIONS, u.APP + 80):
            board = Board()
            board.memory[address] ^= 1
            with self.assertRaises(ValueError):
                self.update(board, self.first)
            self.assertFalse(board.writes)
        board = Board()
        board.flash_id = lambda: 0x1740ef
        with self.assertRaisesRegex(ValueError, "16 MB"):
            self.update(board, self.first)
        self.assertFalse(board.writes)

    def test_split_package_requires_correct_hashes(self):
        path=self.backups/"image.zip"
        base=f"mlx90642-es3x28p-v{self.first.version}"
        files={f"{base}-{name}.bin":data for name,data in
               (("app",self.first.app),("bootloader",self.first.bootloader),("partitions",self.first.partitions))}
        hashes="".join(f"{sha256(data).hexdigest()}  {name}\n" for name,data in files.items())
        for damage in (False,True):
            with ZipFile(path,"w") as z:
                z.comment=hashes.encode("ascii")
                for name,data in files.items():
                    z.writestr(name,data+b"\x00" if damage and name.endswith("-partitions.bin") else data)
            if damage:
                with self.assertRaisesRegex(ValueError,"SHA256SUMS"):
                    u.load_image(path)
            else:
                self.assertEqual(u.load_image(path).fingerprint,self.first.fingerprint)
