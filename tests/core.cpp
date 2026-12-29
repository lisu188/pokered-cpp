#include "red/game.hpp"
#include "red/link.hpp"
#include "red/save.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace red;
namespace fs = std::filesystem;
namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class Action>
void mustFail(Action action, const char* reason) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(reason);
}

void arithmetic() {
    Registers r;
    for (int a = 0; a < 256; ++a) {
        for (int b = 0; b < 256; ++b) {
            for (int c = 0; c <= 1; ++c) {
                r.a = Byte(a);
                r.f = c ? 16 : 0;
                r.add(Byte(b), true);
                const int sum = a + b + c;
                require(r.a == Byte(sum) && r.zero() == !(sum & 255) && r.carry() == (sum >= 256)
                        && bool(r.f & 32) == bool((sum ^ a ^ b) & 16) && !(r.f & 0x4f), "ADC");
                r.a = Byte(a);
                r.f = c ? 16 : 0;
                r.sub(Byte(b), true);
                const int diff = a - b - c;
                require(r.a == Byte(diff) && r.zero() == !(diff & 255) && r.carry() == (diff < 0)
                        && bool(r.f & 32) == bool((diff ^ a ^ b) & 16) && (r.f & 0x4f) == 64, "SBC");
            }
        }
        require(r.rrc(r.rlc(Byte(a))) == a, "rotate");
        require(r.swap(r.swap(Byte(a))) == a, "swap");
    }
    const auto bcd = [](int v) { return Byte((v / 10) * 16 + v % 10); };
    for (int a = 0; a < 100; ++a) for (int b = 0; b < 100; ++b) {
        r.a = bcd(a);
        r.add(bcd(b));
        r.decimalAdjust();
        require(r.a == bcd((a + b) % 100) && r.carry() == (a + b >= 100), "money addition");
        r.a = bcd(a);
        r.sub(bcd(b));
        r.decimalAdjust();
        require(r.a == bcd((a - b + 100) % 100) && r.carry() == (a < b), "money subtraction");
    }
    r.af(0xffff);
    require(r.af() == 0xfff0, "flags mask");
    r.sp = 0xfffc;
    require(r.offsetSP(0xfc) == 0xfff8 && r.f == 0x30, "signed stack displacement");
}

void graphics() {
    Display lcd;
    lcd.background = 0xe4;
    lcd.object0 = 0xe4;
    lcd.object1 = 0x1b;
    lcd.setControl(0xe3);
    lcd.windowY = 1;
    lcd.windowX = 7;
    lcd.tiles[0x1800] = 0xff;
    lcd.tiles[0xff0] = 0x80;
    lcd.tiles[0x1c00] = 1;
    lcd.tiles[0x1011] = 0xff;
    lcd.renderLine(0);
    require(lcd.frame[0] == 1 && lcd.frame[1] == 0, "signed background tile");
    lcd.renderLine(1);
    require(lcd.frame[160] == 2, "window origin");
    lcd.setControl(0xc3);
    lcd.objects[0] = 16;
    lcd.objects[1] = 8;
    lcd.objects[2] = 2;
    lcd.objects[3] = 0x80;
    lcd.tiles[0x20] = lcd.tiles[0x21] = 0xff;
    lcd.renderLine(0);
    require(lcd.frame[0] == 1 && lcd.frame[1] == 3, "object priority");
    lcd.objects[3] = 0x30;
    lcd.tiles[0x20] = 1;
    lcd.tiles[0x21] = 0;
    lcd.renderLine(0);
    require(lcd.frame[0] == 2 && lcd.frame[1] == 0, "object flip and palette");
    lcd.setControl(0);
    require(!lcd.advance(dotsPerFrame) && lcd.ly() == 0, "LCD off");
    lcd.setControl(0x91);
    require(lcd.mode() == 2 && !lcd.advance(80) && lcd.mode() == 3, "OAM to VRAM");
    require(!lcd.advance(172) && lcd.mode() == 0, "HBlank");
    require(lcd.advance(lcd.untilVBlank()) && lcd.ly() == 144 && lcd.mode() == 1, "VBlank");
    lcd.advance(4568);
    require(lcd.ly() == 0 && lcd.mode() == 2, "frame wrap");
}

void raster() {
    Display status;
    status.advance(dotsPerLine + 4);
    require(status.statusMode() == 0, "STAT still reports preceding HBlank");
    status.advance(4);
    require(status.statusMode() == 2, "STAT reaches object search");
    status.scrollX = 2;
    status.advance(72);
    require(status.statusMode() == 2, "STAT load at the transfer boundary");
    status.advance(4);
    require(status.statusMode() == 3, "STAT reaches transfer");
    status.advance(172);
    require(status.statusMode() == 3, "STAT includes fine scrolling");
    status.advance(4);
    require(status.statusMode() == 0, "STAT reaches HBlank after fine scroll");

    Display flash;
    flash.background = 0;
    flash.advance(260);
    flash.setPalette(0, 3);
    flash.advance(flash.untilVBlank());
    require(flash.frame[158] == 0 && flash.frame[159] == 3 && flash.frame[160] == 3,
            "last pixel palette change");

    Display stall;
    stall.setControl(0x93);
    stall.tiles[0] = stall.tiles[1] = 0xff;
    stall.background = 0x40;
    stall.objects[0] = 16;
    stall.objects[1] = 88;
    stall.objects[2] = 1;
    stall.advance(188);
    stall.setPalette(0, 0x80);
    stall.advance(stall.untilVBlank());
    require(stall.frame[79] == 1 && stall.frame[80] == 2, "palette change during sprite fetch");

    Display window;
    window.setControl(0xf1);
    window.background = 0xe4;
    window.windowX = 120;
    window.tiles[0x1c00] = 1;
    window.tiles[0x10] = 0xff;
    window.advance(98);
    window.setWindowX(7);
    window.advance(window.untilVBlank());
    require(window.frame[0] == 0 && window.frame[160] == 1, "missed window trigger");

    Display shift;
    shift.setControl(0xf1);
    shift.background = 0xe4;
    shift.windowX = 7;
    shift.scrollX = 2;
    shift.tiles[0x1c01] = 1;
    shift.tiles[0x10] = 0x80;
    shift.advance(112);
    shift.setWindowX(15);
    shift.advance(shift.untilVBlank());
    require(shift.frame[8] == 0 && shift.frame[9] == 1, "second window trigger");

    Display transfer;
    transfer.setControl(0x93);
    transfer.object0 = 0xe4;
    transfer.objects[0] = 16;
    transfer.objects[1] = 16;
    transfer.objects[2] = 1;
    transfer.tiles[16] = transfer.tiles[18] = 0xff;
    transfer.advance(dotsPerFrame - 500);
    transfer.startObjectTransfer();
    transfer.advance(transfer.untilVBlank());
    require(transfer.frame[8] == 0 && transfer.frame[168] == 1, "sprite fetch during late DMA");

    Display edge;
    edge.setControl(0xf3);
    edge.windowX = 7;
    edge.object0 = 0xe4;
    edge.objects[0] = 16;
    edge.objects[1] = 8;
    edge.objects[2] = 1;
    edge.tiles[16] = edge.tiles[18] = 0xff;
    edge.advance(dotsPerFrame - 532);
    edge.startObjectTransfer();
    edge.advance(edge.untilVBlank());
    require(edge.frame[0] == 0 && edge.frame[160] == 1, "window and object fetch at x=0");

    Display tail;
    tail.setControl(0xf3);
    tail.windowX = 7;
    tail.background = 0;
    tail.objects[0] = tail.objects[4] = 16;
    tail.objects[1] = 72;
    tail.objects[5] = 80;
    tail.advance(288);
    tail.setPalette(0, 0xff);
    tail.advance(tail.untilVBlank());
    require(tail.frame[159] == 0 && tail.frame[160] == 3, "palette write after the last object line pixel");
}

void bus() {
    auto data = std::make_unique<Data>();
    (*data)[2 * bankSize + 1] = 0x67;
    const Program p{*data, {}, nullptr};
    Game g(p);
    g.write(0x2000, 0);
    require(g.bank == 1, "bank zero mapping");
    g.write(0x2000, 2);
    require(g.read(0x4001) == 0x67, "ROM mapping");
    g.write(0xa000, 3);
    g.write(0, 10);
    require(g.read(0xa000) == 255, "disabled RAM write");
    for (Byte i = 0; i < 4; ++i) { g.write(0x4000, i); g.write(0xa010, Byte(i + 10)); }
    for (Byte i = 0; i < 4; ++i) { g.write(0x4000, i); require(g.read(0xa010) == i + 10, "save bank"); }
    g.write(0xc300, 33);
    require(g.read(0xe300) == 33, "echo RAM");
    g.write(0xff46, 0xc3);
    require(g.read(0xfe00) == 33, "sprite DMA");
    g.r.sp = 0xdffe;
    g.push(0x3619);
    require(g.read(0xdffc) == 0x19 && g.pop() == 0x3619 && g.r.sp == 0xdffe, "call stack");
    for (int keys = 0; keys < 256; ++keys) {
        g.keys = Byte(keys);
        g.write(0xff00, 0x20);
        require(g.read(0xff00) == (0xef ^ (keys >> 4)), "direction port");
        g.write(0xff00, 0x10);
        require(g.read(0xff00) == (0xdf ^ (keys & 15)), "button port");
        g.write(0xff00, 0x30);
        require(g.read(0xff00) == 0xff, "DMG detection");
    }
    g.write(0xff04, 0x55);
    g.advance(256);
    require(g.read(0xff04) == 1, "divider");
    g.write(0xff02, 0x81);
    g.advance(4096);
    require(g.read(0xff01) == 0xff && (g.interrupts & 8), "disconnected cable");
    g.write(0xff05, 0xff);
    g.write(0xff06, 0x33);
    g.write(0xff07, 5);
    g.advance(16);
    require(g.read(0xff05) == 0x33 && (g.interrupts & 4), "timer overflow");
    g.write(0xff40, 0);
    g.write(0x8000, 1);
    require(g.read(0x8000) == 1, "LCD off VRAM access");
    g.write(0xff40, 0x91);
    g.advance(80);
    g.write(0x8000, 2);
    require(g.read(0x8000) == 2, "last VRAM transfer before drawing");
    g.advance(4);
    g.write(0x8000, 3);
    require(g.read(0x8000) == 0xff, "VRAM blocked during drawing");
    g.advance(168);
    require(g.read(0x8000) == 0xff, "VRAM blocked until bus reaches HBlank");
    g.advance(4);
    require(g.read(0x8000) == 2, "VRAM ignored blocked write");
    g.pc = 0xc000;
    mustFail([&] { g.dispatch(); }, "Execution of untranslatable RAM was accepted");
}

void serialLink() {
    // HALT with interrupts masked isolates the cable from translated code.
    auto data = std::make_unique<Data>();
    const Program p{*data, {}, nullptr};
    auto first = std::make_unique<Game>(p);
    auto second = std::make_unique<Game>(p);
    auto& left = *first;
    auto& right = *second;
    left.halted = right.halted = true;
    LinkCable wire;
    wire.frame(left, A, right, B);
    require(left.keys == A && right.keys == B && left.now == dotsPerFrame &&
            right.now == dotsPerFrame / 2, "independent local clocks");
    for (int direction = 0; direction < 2; ++direction) {
        Game& driver = direction ? right : left;
        Game& peer = direction ? left : right;
        driver.interrupts = peer.interrupts = 0;
        driver.write(0xff01, 0x35);
        peer.write(0xff01, 0xa2);
        // Both machines listening does not start a transfer.
        driver.write(0xff02, 0x80);
        peer.write(0xff02, 0x80);
        wire.frame(left, 0, right, 0);
        require(!(driver.interrupts & 8) && !(peer.interrupts & 8), "missing serial clock");
        driver.write(0xff02, 0x81);
        wire.frame(left, 0, right, 0);
        require(driver.read(0xff01) == 0xa2 && peer.read(0xff01) == 0x35,
                "serial byte exchange");
        require((driver.interrupts & 8) && (peer.interrupts & 8) &&
                !(driver.read(0xff02) & 0x80) && !(peer.read(0xff02) & 0x80),
                "serial completion flags");
    }
    left.interrupts = right.interrupts = 0;
    left.write(0xff02, 0x81);
    wire.frame(left, 0, right, 0);
    require(left.read(0xff01) == 255 && (left.interrupts & 8) &&
            !(right.interrupts & 8) && wire.transfers() == 2, "unarmed peer");
}

void playback() {
    Audio a;
    a.write(0xff26, 0x80);
    a.write(0xff24, 0x77);
    a.write(0xff25, 1);
    a.write(0xff11, 0x80);
    a.write(0xff12, 0xb0);
    a.write(0xff14, 0x84);
    require((a.read(0xff26) & 1) != 0, "pulse trigger");
    a.advance(frequency / 8);
    require(a.samples().size() == Audio::sampleRate / 4, "audio clock");
    bool nonzero = false;
    for (std::size_t i = 0; i < a.samples().size(); i += 2) {
        require(a.samples()[i] == 0, "audio pan");
        nonzero |= a.samples()[i + 1] != 0;
    }
    require(nonzero, "no pulse output");
    a.write(0xff12, 0);
    require(!(a.read(0xff26) & 1), "DAC disable");
    a.write(0xff30, 0x37);
    a.write(0xff26, 0);
    require(a.read(0xff30) == 0x37 && a.read(0xff24) == 0, "power cycle");
}

void saves() {
    const auto dir = fs::temp_directory_path() /
        ("red-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir), "test directory");
    const auto path = dir / "test.sav";
    Save initial = readSave(path);
    require(erased(initial) && !fs::exists(path), "blank save");
    const auto lock = dir / "test.sav.lock";
    {
        SaveLock owned(path);
        mustFail([&] { SaveLock duplicate(dir / "." / "test.sav"); }, "second writer accepted");
        require(!fs::exists(path), "lock created a live save");
    }
    {
        SaveLock reopened(path);
        require(fs::file_size(lock) == 0, "lock contains data");
    }
    mustFail([&] { validatePaths(path, lock, {}); }, "second save overlaps a lock");
    mustFail([&] { validatePaths(lock, path, {}); }, "first save overlaps a lock");
    mustFail([&] { validatePaths(path, {}, lock); }, "capture overlaps a lock");
    fs::remove(lock);
    initial[0x2599] = 0x50;
    initial[0x3523] = mainChecksum(initial);
    writeSave(path, initial);
    require(readSave(path) == initial, "save round trip");
    Save changed = initial;
    changed[0x2601] ^= 0x80;
    mustFail([&] { writeSave(path, changed); }, "accepted bad checksum");
    require(readSave(path) == initial, "failed save altered old file");
    changed[0x3523] = mainChecksum(changed);
    writeSave(path, changed);
    require(readSave(path) == changed && readSave(dir / "test.sav.bak") == initial, "backup");
    const auto right = dir / "second.sav";
    mustFail([&] { validatePaths(path, dir / "." / "test.sav", {}); }, "two identical saves");
    mustFail([&] { validatePaths(path, dir / "test.sav.bak", {}); }, "save and backup alias");
    mustFail([&] { validatePaths(path, right, path); }, "screenshot could overwrite a save");
    mustFail([&] { validatePaths(path, right, dir / "second.sav.bak"); }, "screenshot and backup alias");
    writeSave(right, initial);
    auto broken = std::make_unique<Save>(changed);
    (*broken)[0x2601] ^= 0x80;
    mustFail([&] { writeSavePair(path, initial, right, *broken); }, "bad trade accepted");
    require(readSave(path) == changed && readSave(right) == initial, "half of an invalid trade persisted");
    require(readSave(dir / "test.sav.bak") == initial && !fs::exists(dir / "second.sav.bak"),
            "invalid trade touched a backup");
    writeSavePair(path, initial, right, changed);
    require(readSave(path) == initial && readSave(right) == changed, "trade saves");
    require(readSave(dir / "test.sav.bak") == changed &&
            readSave(dir / "second.sav.bak") == initial, "trade backups");
    fs::remove(right);
    fs::remove(dir / "second.sav.bak");
    std::ofstream(path, std::ios::binary).put('x');
    mustFail([&] { writeSave(path, changed); }, "overwrote a malformed save");
    require(fs::file_size(path) == 1, "corrupt save lost");
    fs::remove(path);
    fs::remove(dir / "test.sav.bak");
    fs::remove(dir);
}
} // namespace

int main() try {
    arithmetic();
    graphics();
    raster();
    bus();
    serialLink();
    playback();
    saves();
    std::cout << "Arithmetic, graphics, bus, playback and saves passed.\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
