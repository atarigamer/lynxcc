// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public License,
// v. 2.0. If a copy of the MPL was not distributed with this file, You can
// obtain one at https://mozilla.org/MPL/2.0/.
//
// Part of the Lynx Game Development SDK (lynxcc). See doc/licenses.html.
//
// lynxrun - run carts on the GearLynx core and print what they left in memory.
//
// Usage: lynxrun -b boot.rom [options] cart.lnx [options] [cart2.lnx [options]]
//
//   -f N           stop after N frames (default 600); applies to all carts
//   -u ADDR=HEX    stop as soon as memory at ADDR holds these bytes
//   -d ADDR,LEN    print LEN bytes at ADDR at the end
//   -k FRAME=MASK  set the pressed keys from a frame on (hex mask of
//                  GLYNX_Keys; bit 0 A, 1 B, 2 Opt2, 3 Opt1, 4-7 right,
//                  left, down, up, 8 pause)
//   -s FILE        write the last frame as a PNG file
//   -r SEED        seed of the random memory contents at power-on
//
// Addresses are hexadecimal. Options after a cart belong to that cart. Two
// carts run on two consoles connected by a ComLynx cable. Output is one line
// "frames N" or "timeout N" per cart, followed by its dumps in hexadecimal.

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "gearlynx.h"
#include "stb_image_write.h"
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Declared in log.h: keeps the messages of the core off the standard output
bool g_mcp_stdio_mode = true;

struct Frame { u64 start; u32 bit; u16 bits; };

struct Console
{
    std::string rom, shot;
    int stop_addr = -1;
    std::vector<u8> stop;
    std::vector<std::pair<int, int>> dumps;
    std::vector<std::pair<int, int>> keys;
    unsigned seed = 1;
    // The cable, protected by the mutex
    u64 time = 0;
    std::vector<Frame> sent;
    // Result
    int frames = 0;
    bool timeout = false;
    std::vector<u8> memory;
};

static std::vector<Console> consoles;
static std::mutex mutex;
static std::condition_variable changed;
static int max_frames = 600;
static std::vector<u8> boot;

static Console& other(void* me)
{
    return consoles[(Console*) me == &consoles[0] ? 1 : 0];
}

static void publish(u64 start, u32 bit, u16 bits, void* me)
{
    std::lock_guard<std::mutex> lock(mutex);
    ((Console*) me)->sent.push_back({start, bit, bits});
}

static bool sample(u64 cycle, void* me)
{
    std::lock_guard<std::mutex> lock(mutex);
    const std::vector<Frame>& sent = other(me).sent;
    for (size_t i = sent.size(); i-- > 0 && i + 4 > sent.size();)
    {
        const Frame& f = sent[i];
        if (cycle >= f.start && cycle < f.start + (u64) f.bit * 11)
            return (f.bits >> ((cycle - f.start) / f.bit)) & 1;
    }
    return true;
}

static void send_break(bool, u64, void*) {}

// The console that is ahead waits, so a frame is always known before the
// other side samples it (it is published a bit time before it starts).
static void sync(u64 cycle, u32, void* me)
{
    std::unique_lock<std::mutex> lock(mutex);
    ((Console*) me)->time = cycle;
    changed.notify_all();
    changed.wait(lock, [&] { return other(me).time >= cycle; });
}

static void run(Console* c, bool linked)
{
    static const int KEYS = 9;
    GearlynxCore core;
    core.Init();
    core.SetRandomSeed(c->seed);
    core.LoadBiosFromBuffer(&boot[0], (int) boot.size());
    if (!core.LoadROM(c->rom.c_str()))
    {
        fprintf(stderr, "lynxrun: cannot load %s\n", c->rom.c_str());
        exit(1);
    }
    if (linked)
    {
        core.SetComLynxCallbacks(publish, sample, send_break, sync, c);
        core.SetComLynxCableConnected(true);
    }
    std::vector<u8> screen(256 * 256 * 4);
    std::vector<s16> sound(65536);
    u8* ram = core.GetMemory()->GetRAM();
    for (size_t i = 0; i < c->stop.size(); ++i)
        ram[c->stop_addr + i] = 0;

    c->timeout = !c->stop.empty();
    while (c->frames < max_frames)
    {
        for (auto& k : c->keys)
            if (k.first == c->frames)
                for (int b = 0; b < KEYS; ++b)
                    if (k.second >> b & 1)
                        core.KeyPressed((GLYNX_Keys) (1 << b));
                    else
                        core.KeyReleased((GLYNX_Keys) (1 << b));
        int count = 0;
        core.RunToVBlank(&screen[0], &sound[0], &count);
        ++c->frames;
        if (!c->stop.empty() && !memcmp(ram + c->stop_addr, &c->stop[0], c->stop.size()))
        {
            c->timeout = false;
            break;
        }
    }
    if (linked)
    {
        std::lock_guard<std::mutex> lock(mutex);
        c->time = ~(u64) 0;
        changed.notify_all();
    }
    if (c->timeout)
        fprintf(stderr, "stopped at PC $%04X\n", core.GetM6502()->GetState()->PC.GetValue());
    // What the CPU sees, but without the side effects of reading registers
    c->memory.assign(ram, ram + 0x10000);
    if (!c->shot.empty())
    {
        GLYNX_Runtime_Info info;
        core.GetRuntimeInfo(info);
        stbi_write_png(c->shot.c_str(), info.screen_width, info.screen_height, 4,
                       &screen[0], info.screen_width * 4);
    }
}

static void usage(const char* what)
{
    fprintf(stderr, "lynxrun: bad argument %s\n", what);
    exit(2);
}

static int address(const char* s, char separator, const char** rest)
{
    char* end;
    long v = strtol(s, &end, 16);
    if (*end != separator || v < 0 || v > 0xFFFF)
        usage(s);
    *rest = end + 1;
    return (int) v;
}

int main(int argc, char** argv)
{
    Console defaults;
    for (int i = 1; i < argc; ++i)
    {
        const char* a = argv[i];
        if (a[0] != '-')
        {
            consoles.push_back(defaults);
            consoles.back().rom = a;
            continue;
        }
        if (!a[1] || a[2] || ++i >= argc)
            usage(a);
        const char* v = argv[i];
        const char* rest;
        Console& c = consoles.empty() ? defaults : consoles.back();
        switch (a[1])
        {
            case 'b':
            {
                FILE* f = fopen(v, "rb");
                if (!f)
                    usage(v);
                boot.resize(512);
                size_t n = fread(&boot[0], 1, 512, f);
                fclose(f);
                if (n != 512)
                    usage(v);
                break;
            }
            case 'f': max_frames = atoi(v); break;
            case 'r': c.seed = atoi(v); break;
            case 's': c.shot = v; break;
            case 'u':
                c.stop_addr = address(v, '=', &rest);
                c.stop.clear();
                for (unsigned byte; sscanf(rest, "%2x", &byte) == 1; rest += 2)
                {
                    c.stop.push_back((u8) byte);
                    if (!rest[1])
                        break;
                }
                if (c.stop_addr + c.stop.size() > 0x10000)
                    usage(v);
                break;
            case 'd':
            {
                int addr = address(v, ',', &rest), len = atoi(rest);
                if (len < 1 || addr + len > 0x10000)
                    usage(v);
                c.dumps.push_back({addr, len});
                break;
            }
            case 'k':
            {
                const char* eq = strchr(v, '=');
                if (!eq)
                    usage(v);
                c.keys.push_back({atoi(v), (int) strtol(eq + 1, NULL, 16)});
                break;
            }
            default: usage(a);
        }
    }
    if (consoles.empty() || consoles.size() > 2 || boot.empty())
    {
        fprintf(stderr, "Usage: lynxrun -b boot.rom [options] cart.lnx [cart2.lnx]\n");
        return 2;
    }
    if (consoles.size() == 1)
        run(&consoles[0], false);
    else
    {
        std::thread first(run, &consoles[0], true), second(run, &consoles[1], true);
        first.join();
        second.join();
    }
    for (const Console& c : consoles)
    {
        printf("%s %d\n", c.timeout ? "timeout" : "frames", c.frames);
        for (auto& d : c.dumps)
        {
            for (int i = 0; i < d.second; ++i)
                printf("%02x", c.memory[d.first + i]);
            printf("\n");
        }
    }
    return 0;
}
