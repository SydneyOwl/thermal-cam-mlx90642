import { Script } from 'node:vm';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const html = readFileSync(new URL('../prototype.html', import.meta.url), 'utf8');
assert.doesNotMatch(html, /@@[A-Z_]+@@/);
new Script(html.match(/<script>([\s\S]*?)<\/script>/)[1]);
const module = new WebAssembly.Module(Buffer.from(html.match(/atob\('([\w+/=]+)'\)/)[1], 'base64'));
assert.deepEqual(WebAssembly.Module.imports(module), []);
const exported = new Set(WebAssembly.Module.exports(module).map(item => item.name));
for (const [, name] of html.matchAll(/\bcore\.(\w+)/g))
    assert.ok(exported.has(name), 'Missing simulator export: '+name);

function preview(entry = 0) {
    const { exports: core } = new WebAssembly.Instance(module);
    core._initialize();
    core.init(entry);
    let now = 0, frame = 0;
    const decoder = new TextDecoder();
    const read = (ptr, size) => {
        const bytes = new Uint8Array(core.memory.buffer, ptr, size);
        return decoder.decode(size === undefined ? bytes.subarray(0, bytes.indexOf(0)) : bytes);
    };
    const page = () => read(core.page_name());
    const state = () => JSON.parse(read(core.status()));
    function tick(ms = 48) {
        const end = now + ms;
        let draws = 0;
        while (now < end) {
            const next = core.draw(now = Math.min(now + 16, end));
            if (next) { frame = next; draws++; }
        }
        return draws;
    }
    function hits() {
        const words = new Int32Array(core.memory.buffer, core.targets(), 5 * state().count);
        return Array.from({ length: words.length / 5 }, (_, index) => {
            const [x, y, w, h] = words.subarray(index * 5, index * 5 + 5);
            return { x: x + Math.floor(w / 2), y: y + Math.floor(h / 2), label: read(core.hit_label(index)) };
        });
    }
    function tap(label) {
        const available = hits();
        const hit = available.find(button => button.label === label);
        assert.ok(hit, `「${page()}」找不到「${label}」。当前按钮 ${available.map(button => button.label).join('、')}`);
        const [x,y] = state().rotate ? [319-hit.x,239-hit.y] : [hit.x,hit.y];
        core.touch(1, x, y);
        tick(16);
        core.touch(0, x, y);
        tick();
    }
    function csv(name) {
        assert.equal(read(core.csv_name()), name);
        return read(core.csv_data(), core.csv_size());
    }
    tick();
    return { core, page, state, tick, until: ms => tick(ms-now), hits, tap, csv, pixels: () => new Uint16Array(core.memory.buffer,frame,76800),
        network: () => JSON.parse(read(core.network_status())) };
}

{
    const {tap, tick} = preview();
    assert.equal(tick(60000),0);
    tap('系统设置');
    assert.equal(tick(60000),0);
    tap('返回');
    console.log('PASS: launcher and settings stay idle between events');
}

{
    function checking(delay, remove = false) {
        const board = preview(3);
        board.core.next_card_check(delay,remove);
        board.tap('温度条，展开快捷栏');
        board.until(3000);
        assert.equal(board.core.card_check_pending(), Number(delay>0));
        return board;
    }
    for (const delay of [0,50,200,500]) {
        const {core,hits,tap,tick,state,page} = checking(delay);
        const {x,y} = hits().find(t=>t.label==='拍照');
        core.touch(1,x,y);
        tick(16);
        assert.ok(hits().some(t=>t.label==='拍照'));
        const atRelease = core.thermal_crc();
        core.touch(0,x,y);
        tick(700);
        assert.notEqual(core.thermal_crc(), atRelease);
        tap('返回');
        tap('相册');
        assert.equal(state().files,7);
        tap('照片  0000007');
        assert.equal(page(),'照片复测');
        assert.equal(core.thermal_crc(),atRelease);
    }
    for (const cancel of ['leave','remove','lost']) {
        const {core,tap,tick,state} = checking(500,cancel==='remove');
        tap('拍照');
        if (cancel==='leave') tap('返回');
        if (cancel==='lost') { core.touch(3,0,0); tick(); core.touch(4,0,0); tick(); }
        tick(600);
        if (cancel==='remove') {
            assert.equal(state().mounted,0);
            for (const s of ['返回','系统设置','存储管理','重新检测','返回','返回']) tap(s);
        }
        tap('相册');
        assert.equal(state().files,6);
    }
    const movie = checking(500);
    movie.tap('录像');
    movie.tick(600);
    assert.equal(movie.state().recording,1);
    movie.tap('停止录像');
    const album = preview();
    album.core.next_card_check(500,false);
    album.until(3000);
    album.tap('相册');
    album.tick(600);
    assert.equal(album.page(),'相册');
    assert.equal(album.state().files,6);
    const settings = preview();
    settings.core.next_card_check(500,false);
    settings.until(3000);
    settings.tap('系统设置');
    assert.equal(settings.tick(600),0);
    settings.core.next_card_check(500,false);
    settings.until(6000);
    settings.tap('存储管理');
    assert.ok(!settings.hits().some(h=>h.label==='安全弹出'));
    assert.equal(settings.tick(600),1);
    assert.ok(settings.hits().some(h=>h.label==='安全弹出'));
    console.log('PASS: card check delays, exact photo at release, cancellation, recording and album');
}

{
    const {core, tap, tick, state} = preview();
    const initial = core.directory_opens_count();
    tap('相册');
    tap('下一页');
    tap('上一页');
    tap('照片');
    assert.equal(state().files, 4);
    tap('录像');
    assert.equal(state().files, 2);
    tap('全部');
    assert.equal(core.directory_opens_count(), initial);
    tap('返回');
    tap('热像仪');
    tick(400);
    tap('温度条，展开快捷栏');
    tap('拍照');
    tap('返回');
    tap('相册');
    assert.equal(state().files, 7);
    assert.equal(core.directory_opens_count(), initial + 3);
    tap('下一页');
    assert.equal(core.directory_opens_count(), initial + 3);
    console.log('PASS: cached album pages and filters, one new scan after capture');
}

{
    const board = preview();
    const { page, state, tap, tick, csv } = board;
    assert.equal(state().files, 6);
    tap('热像仪');
    tick(400);
    tap('温度条，展开快捷栏');
    tap('拍照');
    tap('温度条，展开快捷栏');
    tap('录像');
    assert.equal(state().recording, 1);
    tick(760);
    tap('停止录像');
    assert.equal(state().recording, 0);
    tap('返回');
    tap('相册');
    assert.equal(state().files, 8);
    tap('录像  0000008');
    assert.equal(page(), '录像回放');
    tick(450);
    if (state().playing) tap('暂停');
    assert.ok(state().index > 0);
    tap('复测');
    assert.equal(page(), '录像复测');
    tap('返回');
    tap('返回');
    tap('照片  0000007');
    assert.equal(page(), '照片复测');
    tap('CSV');
    assert.match(csv('T0000009.CSV'), /\d+\.\d/);
    tap('返回');
    tap('下一页');
    tap('下一页');
    tap('照片  0000002');
    assert.equal(page(), '预览');
    tap('返回');
    tap('返回');
    tick(350);
    tap('系统设置');
    tap('存储管理');
    tap('安全弹出');
    assert.equal(state().mounted, 0);
    tap('重新检测');
    assert.equal(state().mounted, 1);
    console.log('PASS: BMP and THM, recording, review, CSV, card eject and remount in WebAssembly');
}

{
    const { page, state, tap, tick } = preview();
    tap('热像仪');
    tick(400);
    for (let i=0;i<12;i++) {
        tap('温度条，展开快捷栏');
        tap('录像');
        assert.equal(state().recording,1);
        tick(760);
        tap('停止录像');
        assert.equal(state().recording,0);
    }
    tap('返回');
    tap('相册');
    assert.equal(state().files,18);
    tap('录像  0000018');
    assert.equal(page(),'录像回放');
    tick(450);
    assert.ok(state().index>0);
    console.log('PASS: 12 consecutive thermal recordings, fresh queues and final clip playback');
}

{
    const { core, page, network, tap, tick, hits, pixels } = preview(2);
    function progress(message, min, max=min) {
        const view=network();
        assert.equal(view.message,message);
        assert.ok(view.progress>=min && view.progress<=max, message+' '+view.progress);
        assert.equal(view.bootable,0);
        assert.equal(hits().length,0);
        const bar=pixels().subarray(154*320+20,154*320+300);
        assert.equal(bar.filter(pixel=>pixel===0x5f5b).length,Math.floor(280*view.progress/100));
        return view.progress;
    }
    tap('联网与更新');
    tap('备份');
    assert.equal(network().message,'请先连接 Wi-Fi');
    tap('设置 Wi-Fi');
    tap('Wi-Fi');
    tap('选择网络');
    tick(550);
    tap('Guest');
    tick(1160);
    tap('返回');
    for (const action of ['备份','还原']) {
        const row=hits().find(h=>h.label===action);
        tap(action);
        // A second tap at the same position cannot confirm the operation.
        core.touch(1,240,row.y);
        tick(16);
        core.touch(0,240,row.y);
        tick(4400);
        assert.equal(network().bootable,1);
        assert.equal(network().progress,-1);
        assert.ok(hits().some(h=>h.label==='确认'+action));
        tap('取消');
        assert.equal(page(),'联网与更新');
    }
    tap('备份');
    core.network_scenario(2);
    tick();
    tap('确认备份');
    assert.equal(network().message,'请先连接 Wi-Fi');
    tap('完成');
    core.network_scenario(0);
    tick(1160);
    tap('还原');
    tap('确认还原');
    progress('正在查找本机备份',5);
    tick(550);
    assert.equal(network().message,'没有本机备份');
    tap('完成');
    tap('备份');
    tap('确认备份');
    progress('正在读取并加密',5);
    tick(550);
    const uploaded=progress('正在上传备份',11,89);
    tick(800);
    progress('正在上传备份',uploaded+1,89);
    tick(650);
    progress('等待服务器确认',90);
    tick(450);
    assert.equal(network().message,'备份成功');
    assert.equal(network().progress,100);
    tap('完成');
    core.network_restore(1,2);
    tick(1160);
    assert.equal(network().saved,2);
    tap('还原');
    tap('返回');
    tick(4400);
    assert.equal(network().saved,2);
    core.network_scenario(4);
    tick();
    tap('还原');
    tap('确认还原');
    tick(1200);
    assert.equal(network().message,'传输失败 请重试');
    assert.equal(network().progress,-1);
    assert.equal(network().saved,2);
    tap('完成');
    core.network_scenario(5);
    tick();
    tap('还原');
    tap('确认还原');
    tick(2450);
    assert.equal(network().message,'备份校验失败');
    assert.equal(network().progress,-1);
    assert.equal(network().saved,2);
    tap('完成');
    core.network_scenario(0);
    tick();
    tap('还原');
    tap('确认还原');
    tick(600);
    const downloaded=progress('正在下载备份',11,64);
    tick(800);
    progress('正在下载备份',downloaded+1,64);
    tick(600);
    progress('正在校验备份',65);
    tick(600);
    progress('正在写入设置',71,94);
    tick(600);
    progress('正在回读校验',95);
    tick(400);
    progress('还原成功，正在重启',100);
    tick(1800);
    assert.equal(page(),'主页');
    assert.equal(network().saved,1);
    assert.equal(network().link,'已连接');
    console.log('PASS: backup/restore confirmation, cancellation, recheck, LCD progress, errors and restored network');
}

{
    const { core, page, network, tap, tick, hits } = preview(2);
    tap('联网与更新');
    tap('Wi-Fi 设置');
    tap('Wi-Fi');
    tap('选择网络');
    tick(550);
    tap('Guest');
    tick(1160);
    assert.equal(network().link, '已连接');
    tap('返回');
    assert.ok(!hits().some(h => h.label === '远程调试'));
    tap('返回');
    tap('系统维护');
    tap('远程调试');
    tap('电脑地址');
    tap('保存');
    assert.equal(page(), '电脑地址');
    for (const key of '192.168.1.2') tap(key);
    tap('保存');
    tap('设备配对');
    tap('生成配对码');
    tap('返回');
    tap('连接');
    tick(1160);
    tap('允许执行 5 分钟');
    assert.ok(hits().some(hit => hit.label === '撤销授权'));
    tap('撤销授权');
    tap('断开');
    tap('返回');
    assert.equal(page(), '系统维护');
    tap('返回');
    tap('联网与更新');
    core.network_scenario(5);
    tick();
    tap('检查更新');
    tick(800);
    tap('继续安装');
    tap('确认安装');
    tick(6200);
    assert.equal(network().message, '签名或镜像校验失败');
    console.log('PASS: offline Wi-Fi, remote debug UI and OTA scenarios in WebAssembly');
}

{
    const {core, page, state, hits, tap, tick, network, pixels} = preview();
    const crop = (x,y,w,h) => {
        const lcd = pixels();
        return Array.from({length:h},(_,i) => lcd.slice((y+i)*320+x,(y+i)*320+x+w));
    };
    const battery = crop(0,0,80,40);
    const actions = () => crop(187,0,133,40);
    const resting = actions();
    const links = new Set();
    function checkLink(expected) {
        assert.equal(network().link,expected);
        links.add(crop(80,0,107,40).join());
        assert.deepEqual(crop(0,0,80,40),battery);
        assert.deepEqual(actions(),resting);
    }
    assert.equal(state().batteryPercent,70);
    checkLink('已关闭');
    core.network_restore(1,-1); tick(); checkLink('未连接');
    core.network_restore(1,1); tick(); checkLink('连接中');
    tick(1200); checkLink('已连接');
    assert.equal(links.size,4);
    core.touch(1,145,20); tick(); core.touch(0,145,20); tick();
    assert.equal(page(),'主页'); // A status tap must not open FTP.
    // The entire visible gap is inert, including the two edge pixels.
    for (let x=250;x<256;x++) {
        assert.equal(pixels()[20*320+x],pixels()[0]);
        core.touch(1,x,20); tick();
        assert.deepEqual(actions(),resting);
        core.touch(0,x,20); tick();
        assert.equal(page(),'主页');
    }
    // Dragging across the gap must not activate either action.
    for (const [x,other] of [[249,256],[256,249]]) {
        core.touch(1,x,20); tick();
        assert.notDeepEqual(actions(),resting);
        core.touch(0,other,20); tick();
        assert.equal(page(),'主页');
        assert.deepEqual(actions(),resting);
    }

    tap('系统设置');
    const back = () => ({target:hits().find(h=>h.label==='返回'),pixels:crop(0,0,80,36)});
    const standard = back();
    tap('返回'); tap('频谱仪'); tick(300);
    assert.deepEqual(back(),standard);
    const sampling = crop(240,0,80,36);
    tap('暂停');
    assert.notDeepEqual(crop(240,0,80,36),sampling);
    assert.deepEqual(back(),standard);
    tap('瀑布图');
    assert.deepEqual(back(),standard);
    tap('返回');
    assert.equal(page(),'主页');
    console.log('PASS: launcher Wi-Fi states, FTP boundary and shared spectrum/waterfall header');
}

{
    const {core, page, state, hits, tap, tick} = preview();
    const labels = () => hits().map(h => h.label);
    const path = (...steps) => steps.forEach(tap);
    assert.equal(page(), '主页');
    assert.deepEqual(labels(), ['FTP 传输','关机','热像仪','频谱仪','相册','系统设置']);
    // The two gutters are inactive, even after a press starts on a tile.
    for (const [x, y] of [[159, 75], [70, 138], [159, 138]]) {
        core.touch(1, x, y); tick(); core.touch(0, x, y); tick();
        assert.equal(page(), '主页');
        core.touch(1, 80, 90); tick(); core.touch(0, x, y); tick();
        assert.equal(page(), '主页');
    }
    for (const name of ['频谱仪','相册','系统设置']) {
        tap(name);
        assert.equal(page(), name);
        tap('返回');
        assert.equal(page(), '主页');
    }
    path('系统设置','电池诊断','返回','屏幕与待机','屏幕亮度','75%','保存','屏幕旋转','180°','保存','返回','返回');
    assert.equal(state().rotate, 1);
    tap('热像仪');
    tick(400);
    assert.deepEqual(labels(), ['返回','热像设置','温度条，展开快捷栏']);
    tap('温度条，展开快捷栏');
    assert.deepEqual(labels().slice(-4), ['全屏','冻结','拍照','录像']);
    path('全屏','展开快捷栏','退出全屏','热像设置');
    assert.deepEqual(labels(), ['返回','测温','热像显示','刷新档位','照片格式','重置热像设置']);
    path('热像显示','左右镜像','开启','保存','返回','照片格式','仅 BMP','保存','刷新档位','4 Hz','保存','返回');
    path('温度条，展开快捷栏','冻结','热像设置','重置热像设置');
    assert.deepEqual(labels(), ['取消','确认重置']);
    assert.equal(state().rate, 4);
    tap('取消');
    assert.equal(page(), '热像设置');
    assert.equal(state().thm, 0);
    path('重置热像设置','确认重置');
    assert.equal(page(), '主屏');
    assert.deepEqual([state().rate,state().thm,state().rotate,state().light,state().frozen,state().files],[8,1,1,75,1,6]);
    path('返回','关机');
    assert.equal(state().idle, 2);
    core.touch(1,50,90);
    core.touch(0,50,90);
    tick();
    assert.equal(page(), '主页');
    tap('热像仪');
    tick(400);
    core.input(2);
    tick();
    assert.equal(page(), '探头故障');
    path('联网与更新','返回','返回');
    assert.equal(page(), '主页');
    console.log('PASS: launcher, rotation, thermal settings, reset confirmation, wake and fault recovery');
}

{
    const {core,tap,page,tick,hits,state}=preview();
    core.network_restore(1,1);
    tick(3500);
    tap('FTP 传输');
    tap('开启 FTP');
    tick(4200);
    tap('允许读写');
    tick(2600);
    assert.ok(!hits().some(h=>h.label==='允许读写'));
    tick(5200);
    tap('关闭 FTP');
    tick();
    tap('返回');
    assert.equal(page(),'主页');
    tap('系统设置'); tap('存储管理'); tap('FTP 传输');
    tap('开启 FTP'); tap('返回'); tick();
    assert.ok(hits().some(h=>h.label==='开启 FTP'));
    tap('返回');
    assert.equal(page(),'存储管理');
    assert.equal(core.formats(),0);
    tap('格式化 SD 卡'); tap('取消');
    assert.equal(page(),'存储管理');
    tap('格式化 SD 卡'); tap('继续'); tap('取消');
    assert.equal(page(),'存储管理');
    assert.equal(core.formats(),0);
    tap('格式化 SD 卡'); tap('继续'); tap('确认格式化'); tick(500);
    assert.equal(core.formats(),1);
    assert.equal(page(),'存储管理');
    assert.ok(hits().some(h=>h.label==='安全弹出'));
    tap('返回'); tap('返回'); tap('相册');
    assert.equal(state().files,0);
    tap('返回'); tap('热像仪'); tick(400);
    tap('温度条，展开快捷栏'); tap('拍照'); tap('返回'); tap('相册');
    assert.ok(hits().some(h=>h.label==='照片  0000001'));
    console.log('PASS: SD format cancellations, erase, mount and new photo');
    console.log('PASS: FTP launcher, read/write consent, cancellation and storage entry');
}
