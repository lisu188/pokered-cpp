#include "red/game.hpp"

#include <algorithm>
#include <bit>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace red {
Game::Game(const Program& program) : program_(program) {
    // Deterministic entry after the boot sequence, measured at 00:0100
    // with the independent DMG replay. No boot image is needed.
    r.af(0x01d0);
    r.de(0x008f);
    r.hl(0x0087);
    divider_ = 0xc6f4;
    interrupts = 1;
    display.advance(145 * dotsPerLine + 112);
    sram.fill(0xff);
    completedSave.fill(0xff);
}

void Game::advance(unsigned clocks) {
    now += clocks;
    if (display.advance(clocks)) {
        ++vblanks;
        interrupts |= 1;
    }
    // Red normally leaves TAC disabled. DIV is sampled by the RNG even
    // when the LCD is disabled or the game is waiting for VBlank.
    if (timerControl_ & 4) {
        constexpr unsigned periods[] = {1024, 16, 64, 256};
        const unsigned p = periods[timerControl_ & 3];
        unsigned count = ((divider_ & (p - 1)) + clocks) / p;
        while (count--) {
            if (++timer_ == 0) { timer_ = modulo_; interrupts |= 4; }
        }
    }
    divider_ = Word(divider_ + clocks);
    if (serialLeft_ && (serialLeft_ -= int(clocks)) <= 0) {
        serialLeft_ = 0;
        serialControl_ &= 0x7f;
        serialData_ = 0xff;
        interrupts |= 8;
    }
}

void Game::interrupt() {
    const unsigned mask = enabled & interrupts & 31;
    const unsigned bit = std::countr_zero(mask);
    interrupts &= Byte(~(1u << bit));
    disableInterrupts();
    push(pc);
    pc = Word(0x40 + 8 * bit);
    advance(20);
}

Word Game::dispatch() {
    Word next;
    if (useNative && nativeRoutine(next)) {
        ++nativeCalls;
        return next;
    }
    if (pc >= 0xff80 && pc <= 0xff89) return program_.dma(*this, pc);
    if (pc >= 0x8000) return unmapped(pc);
    return program_.banks[pc < 0x4000 ? 0 : bank](*this, pc);
}

void Game::runUntil(Tick end, int stopPC, Stop stop) {
    deadline_ = end;
    stop_ = stop;
    while (now < deadline_ && pc != stopPC) {
        if (halted) {
            if (!pending()) {
                auto wait = std::min<Tick>(deadline_ - now, display.untilVBlank());
                if (serialLeft_) wait = std::min<Tick>(wait, serialLeft_);
                if (timerControl_ & 4) wait = std::min<Tick>(wait, 4);
                advance(unsigned(wait));
                continue;
            }
            halted = false;
        }
        if (ime && pending()) { interrupt(); continue; }
        pc = dispatch();
    }
}

void Game::runFrame(Byte buttons) {
    keys = buttons;
    audio.discard();
    // Absolute deadlines carry the last instruction's overshoot to the next
    // frame. The host still polls events while the game disables its LCD.
    if (now > nextFrame_ + 24) nextFrame_ = now;
    nextFrame_ += dotsPerFrame;
    runUntil(nextFrame_);
    audio.advance(now);
    ++frames;
}

Byte Game::joypad() const {
    Byte low = 15;
    if (!(select_ & 0x10)) low &= Byte(~(keys >> 4));
    if (!(select_ & 0x20)) low &= Byte(~keys);
    return Byte(0xc0 | select_ | low);
}

Byte Game::read(Word address) {
    if (address < 0x4000) return program_.data[address];
    if (address < 0x8000) return program_.data[bank * bankSize + (address & 0x3fff)];
    if (address < 0xa000) return display.vramAllowed() ? display.tiles[address - 0x8000] : Byte(0xff);
    if (address < 0xc000)
        return ramEnabled && ramBank < 4 ? sram[ramBank * 8192 + (address & 0x1fff)] : Byte(0xff);
    if (address < 0xfe00) return ram[address & 0x1fff];
    if (address < 0xfea0) return display.objects[address - 0xfe00];
    if (address < 0xff00) return 0xff;
    if (address >= 0xff80) return address == 0xffff ? enabled : high[address - 0xff80];
    return readPort(address);
}

void Game::write(Word address, Byte value) {
    if (address < 0x2000) ramEnabled = (value & 15) == 10;
    else if (address < 0x4000) {
        bank = Byte(value & 63);
        if (!bank) bank = 1;
    } else if (address < 0x6000) ramBank = value;
    else if (address < 0x8000) return; // No real-time clock on this cartridge.
    else if (address < 0xa000) {
        if (display.vramAllowed()) display.tiles[address - 0x8000] = value;
    } else if (address < 0xc000) {
        if (ramEnabled && ramBank < 4) sram[ramBank * 8192 + (address & 0x1fff)] = value;
    } else if (address < 0xfe00) ram[address & 0x1fff] = value;
    else if (address < 0xfea0) display.objects[address - 0xfe00] = value;
    else if (address < 0xff00) return;
    else if (address == 0xffff) enabled = value;
    else if (address >= 0xff80) high[address - 0xff80] = value;
    else writePort(address, value);
}

Byte Game::readPort(Word address) {
    if (address >= 0xff10 && address <= 0xff3f) {
        audio.advance(now);
        return audio.read(address);
    }
    switch (address) {
    case 0xff00: return joypad();
    case 0xff01: return serialData_;
    case 0xff02: return Byte(serialControl_ | 0x7e);
    case 0xff04: return hi(divider_);
    case 0xff05: return timer_;
    case 0xff06: return modulo_;
    case 0xff07: return Byte(0xf8 | timerControl_);
    case 0xff0f: return Byte(interrupts | 0xe0);
    case 0xff40: return display.control;
    case 0xff41: return Byte(0x80 | stat_ | (display.ly() == display.compare ? 4 : 0) | display.statusMode());
    case 0xff42: return display.scrollY;
    case 0xff43: return display.scrollX;
    case 0xff44: return display.ly();
    case 0xff45: return display.compare;
    case 0xff46: return dma_;
    case 0xff47: return display.background;
    case 0xff48: return display.object0;
    case 0xff49: return display.object1;
    case 0xff4a: return display.windowY;
    case 0xff4b: return display.windowX;
    default: return 0xff;
    }
}

void Game::writePort(Word address, Byte value) {
    if (address >= 0xff10 && address <= 0xff3f) {
        audio.advance(now);
        audio.write(address, value);
        return;
    }
    switch (address) {
    case 0xff00: select_ = value & 0x30; break;
    case 0xff01: serialData_ = value; break;
    case 0xff02:
        serialControl_ = value;
        serialLeft_ = (value & 0x81) == 0x81 ? 4096 : 0;
        break;
    case 0xff04: audio.advance(now); audio.resetDivider(); divider_ = 0; break;
    case 0xff05: timer_ = value; break;
    case 0xff06: modulo_ = value; break;
    case 0xff07: timerControl_ = value & 7; break;
    case 0xff0f: interrupts = value & 31; break;
    case 0xff40:
        if (stop_ == Stop::lcdChange && display.enabled() != bool(value & 0x80))
            deadline_ = now;
        display.setControl(value);
        break;
    case 0xff41: stat_ = value & 0x78; break;
    case 0xff42: display.scrollY = value; break;
    case 0xff43: display.scrollX = value; break;
    case 0xff45: display.compare = value; break;
    case 0xff46:
        dma_ = value;
        for (int i = 0; i < 160; ++i) display.objects[i] = read(pair(value, Byte(i)));
        display.startObjectTransfer();
        break;
    case 0xff47: case 0xff48: case 0xff49: display.setPalette(address - 0xff47, value); break;
    case 0xff4a: display.windowY = value; break;
    case 0xff4b: display.setWindowX(value); break;
    default: break;
    }
}

void Game::markSaved() {
    completedSave = sram;
    ++saveGeneration;
}

State Game::state() const {
    return {ram[0x135e], ram[0x1362], ram[0x1361], ram[0x109], ram[0x1057], ram[0x1163],
            ram[0x1717], ram[0x118c], ram[0x1356], ram[0xc26],
            pair(ram[0x116c], ram[0x116d]), pair(ram[0xfe6], ram[0xfe7])};
}

std::string Game::describe() const {
    const auto s = state();
    std::ostringstream out;
    out << "frame=" << frames << " vblanks=" << vblanks << " clocks=" << now
        << " pc=" << std::hex << std::setfill('0') << std::setw(2) << int(pc < 0x4000 ? 0 : bank)
        << ':' << std::setw(4) << pc << " sp=" << std::setw(4) << r.sp
        << " af=" << std::setw(4) << r.af() << " bc=" << std::setw(4) << r.bc()
        << " de=" << std::setw(4) << r.de() << " hl=" << std::setw(4) << r.hl()
        << std::dec << " map=" << int(s.map) << " x=" << int(s.x) << " y=" << int(s.y)
        << " facing=" << int(s.facing) << " battle=" << int(s.battle) << " party=" << int(s.party)
        << " starter=" << int(s.starter) << " level=" << int(s.level) << " hp=" << s.hp
        << " enemyHP=" << s.enemyHP << " badges=" << int(s.badges) << " menu=" << int(s.menu)
        << " saves=" << saveGeneration;
    return out.str();
}

Word Game::unmapped(Word address) const {
    std::ostringstream out;
    out << "No translated entry at $" << std::hex << address << " (" << describe() << ')';
    throw std::runtime_error(out.str());
}
} // namespace red
