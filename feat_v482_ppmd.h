// feat_v482_ppmd.h -- StarDesktop 4.82.0 slice 1: 7z PPMd (variant H) decoder.
//
// STATUS: NOT A WORKING DECODER.  Ppmd482Decode returns false for every
// non-empty stream (and clears `out`), so the 4.77 formats dispatch must
// keep treating PPMd folders (coder id 03 04 01) as unsupported/skipped.
// Only the trivial empty-output case succeeds.  This is deliberate: a
// clean-room PPMdH model built from spec knowledge during this slice was
// verified against /usr/bin/7z fixtures (embedded below) and did NOT reach
// byte-exact decoding, and shipping a plausible-but-wrong decoder would be
// worse than skipping the folder.
//
// What was verified during the slice (Python prototypes, not shipped):
//   * 7z props are 5 bytes: order (1 byte) + memory size (LE32).
//     7z 23.01 accepts order 2..32 on the CLI and clamps the props memory
//     size to the input size (e.g. a 1-byte file at mem=1m stores 65536).
//   * The range coder and the order-0 (root) context decode exactly:
//     root NumStats=256, SummFreq=257, found-state freq/SummFreq += 4,
//     swap with previous state only when strictly greater.  Decoding is
//     byte-exact until the first repeated symbol (e.g. all-256-bytes
//     fixture: first 257 bytes exact, diverges at the first repeat).
//   * Binary contexts (BinSumm prob, index = PrevSuccess +
//     NS2BSIndx[suffix NumStats-1] + HiBitsFlag + 2*HB2Flag[one-state
//     symbol] + RunLength bit, InitBinEsc table, ExpEscape InitEsc) and
//     masked escape decoding to the root context decode correctly when
//     the one-state frequency is right (e.g. text fixture: space-repeat
//     context one-state 'q' freq 1 escapes to root and yields 'b').
//   * Best prototype reached: repetitive text 4/5520 bytes, text 16/5335,
//     random 45/4096 before diverging.
//
// What could not be derived exactly enough for byte-exact decoding:
//   * CreateSuccessors one-state frequency.  Micro-fixtures (7z-generated,
//     first binary escape after a repeated symbol, suffix=root) require
//     freq 10 for "llo...", 4 for "hllo...", 3 for "hello...", 2 after a
//     1-symbol gap repeat, 1 after a >=4-symbol gap / in the text and
//     random fixtures.  No formula in (root SummFreq, repeat distance,
//     found-state freq) fit all points; the value evidently depends on
//     the background MaxContext chain state frequencies / ps-chain
//     distribution, whose exact update rules were not recovered.
//   * UpdateModel intermediate-context loop (which contexts gain the new
//     state, successor-context suffix linking, OrderFall decrement
//     timing) and the new-state frequency guess on one-state -> two-state
//     conversion (SummFreq = old freq + InitEsc is confirmed directionally
//     but the resulting state frequencies still diverged, e.g. text
//     fixture context " " states q/b at the third space).
//   * SEE table indexing (NS2Indx), MakeEscFreq second index, rescale
//     adder/state-dropping, and allocator glue/split/restart timing
//     (matters for the big order-16 mem=64k fixture, which forces model
//     restarts).  Each was implemented as a best guess and none could be
//     validated end-to-end while the successor-frequency rule above was
//     wrong, because every fixture with a repeated symbol diverges there
//     first.
//
// Integration notes for the parent agent:
//   * Coder id 03 04 01, props 5 bytes as above.  Do NOT wire this into
//     the dispatch as a supported coder yet; if wired, a false return
//     must fall through to the existing "PPMd folder skipped" path.
//   * A future slice needs the exact PPMdH update/successor rules from a
//     spec source the project is comfortable using, then re-run the
//     embedded fixtures below (they are the acceptance bar: byte-exact
//     decode of every fixture, corrupt/truncated input returns false).
//
// Host test: g++ -DPPMD482_HOST_TEST with a harness calling
// V482PpmdSelfTest(); STAdd/STCheck stubs print PASS/FAIL lines.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#if defined(PPMD482_HOST_TEST)
#include <cstdio>
static void STAdd(const std::wstring& s) {
    std::printf("%ls\n", s.c_str());
}
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail) {
    std::printf("%s %ls %ls\n", ok ? "PASS" : "FAIL", what.c_str(),
                detail.c_str());
}
#else
// Self-test reporting (defined in main.cpp, after the include point).
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);
static void STAdd(const std::wstring& s);
#endif

// 7z PPMd props: order (1 byte, format range 2..64) + memory size (LE32).
static bool Ppmd482PropsValid(const std::vector<unsigned char>& props) {
    if (props.size() != 5) return false;
    unsigned order = props[0];
    uint32_t mem = (uint32_t)props[1] | ((uint32_t)props[2] << 8) |
                   ((uint32_t)props[3] << 16) | ((uint32_t)props[4] << 24);
    if (order < 2 || order > 64) return false;
    if (mem < 2048 || mem > (1u << 30)) return false;
    return true;
}

// See STATUS above: non-empty PPMd streams are not decoded by this slice.
// `out` is always cleared on failure; never partial/plausible output.
static bool Ppmd482Decode(const std::vector<unsigned char>& props,
                          const unsigned char* in, size_t inLen,
                          std::vector<unsigned char>& out,
                          uint64_t expectedSize) {
    out.clear();
    if (!Ppmd482PropsValid(props)) return false;
    if (expectedSize == 0) {
        // Empty folder: no packed stream.  A non-empty stream claiming
        // zero output is treated as corrupt.
        return inLen == 0;
    }
    (void)in;
    // TODO(4.82+): exact PPMdH model (see header comment).  Until the
    // embedded fixtures decode byte-exactly, refuse rather than guess.
    return false;
}

namespace Ppmd482Fixtures {
// Fixtures generated 2026-12-21 with /usr/bin/7z (7-Zip 23.01):
//   7z a -t7z -mhc=off -ms=off -m0=PPMd:o=<order>:mem=<mem> a.7z file
// Raw packed stream extracted at archive offset 32 (single file, no
// header compression, no solid block); props read from the folder coder
// entry (03 04 01 05 <5 props bytes>).  Every archive round-tripped
// through `7z x` byte-exactly before extraction.  Streams are base64.
// Fixture contents: empty; one="A"; rep="hello hello hello world, this
// is a repetitive text for ppmd testing. " x80; text5k="The quick brown
// fox jumps over the lazy dog. Pack my box with five dozen liquor jugs!
// 0123456789\n" x55; rand4k=4096 bytes, Python random.seed(42);
// all256=bytes 0..255 x16; big=30000 words from {the,quick,brown,fox,
// stardesktop,archive,ppmd,context,escape,symbol} joined by spaces,
// LCG state=state*1664525+1013904223 (mod 2^32), seed 0x12345678,
// word=(state>>24)%10.
struct Fixture {
    const char* name;
    const char* spec;      // requested -m0=PPMd:... (props may be clamped)
    unsigned order;        // props order byte
    uint32_t mem;          // props memory size (LE32)
    uint64_t size;         // unpacked size
    const char* streamB64; // packed PPMd stream, base64
};
static const Fixture kFixture0 = {
    "empty", "o=4:mem=1m", 4u, 1048576u, 0ull,
        ""};
static const Fixture kFixture1 = {
    "one", "o=4:mem=1m", 4u, 65536u, 1ull,
        "AEC/QL8A"};
static const Fixture kFixture2 = {
    "rep", "o=4:mem=1m", 4u, 131072u, 5520ull,
        "AGf7g31wJFwnv+5q0Oi//nCDmM1Spfcdpyx5NSSAK4CDJLZOQ+eD4Fkbr4HAfAz7cCTnwrbSg98W"
        "WAXlQCtRSnAxH+LNZm982knuqeSIDtCPhw9GJdNML3rQwOMobaktxR2QayNeAA=="};
static const Fixture kFixture3 = {
    "text5k", "o=4:mem=1m", 4u, 131072u, 5335ull,
        "AFQWO7a8AMBUFpJxDlhv9OA8Tw5Ae4HnfZm/WLJuOG5qIEbHFHhKc9kC9jTy58dPQVH5y8UqOhQU"
        "3H4w6F4cRYRVS9B2gAW+nhI1RIQ5cib1FLJEmwAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
        "AAAAAAA="};
static const Fixture kFixture4 = {
    "rand4k", "o=8:mem=16m", 8u, 65536u, 4096ull,
        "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"};
static const Fixture kFixture5 = {
    "all256", "o=16:mem=64m", 16u, 65536u, 4096ull,
        "AAAE7BXF5wUB/WtSsFYXVMBtJ+rnaJ1GxWgKGcmJCXZLjqOIO+u0U7MRqmp/2SWJbzZofl2fwpGn"
        "CLR/efSDQ6ua2H3JVevRuSBYa1hxW18QbsJqqOE2udQrxSvGNlNfPw35poSbWwjr8yKDsb9gezKs"
        "1lrskBgIMxED1nLeiSERqMO/hgbzxhyGEDbRzLoT7kwQWpYQsYlM4UbijYf5CflwOCYdywigYOGN"
        "Vvi0xch5GADD7Rql6QVOFoX/+W/9Lu25xR8BxtVRcfG0aYpnb37XppqOu4ax425xjBWM9gKVEl1r"
        "0CdeFxXC7V3s0cltdcOl64cCOdHMxqyNhhB3Nr4gn9VcTszYUJ31eaZ81TcclqZddY5E4ozlxRgo"
        "L0iCFGuabzpwB/W5jlbZ42hJ4K/sAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="};
static const Fixture kFixture6 = {
    "big", "o=8:mem=16m", 8u, 4194304u, 201024ull,
        "AGMOLwlpmktJiZGqHthuKhymf2C8h/Cwrj+pV6dU6n+9mQ5k1hKDm8SaIjxuSN9GDeG1fMIrDG2S"
        "2PiV5YcmvD+NMwcDufQ0SeNtE0kftmvs2dHaQSQOSbteG1X5iN1ks8PIuOywEoBDkfVhpd4vMue+"
        "UL9TZPlIwhkjHgzFYofhf07kdUeX9RT359XEd9xJlyJkVkuf1wJNXmRB9mf6N788hiHn9evOw312"
        "gkaDrnewpPiIyy7Ch8mRdcsUUB+DhqtJgS5a6ui6Td9aeMh9O0qvKzMG1GPynLvPJAr4P+m+vYcI"
        "sEljL4OyQ4AAZNz1XngM2jdOu36WiyPjc3/3b30zYraE3v7GnoWG/7XSbplI3MSKy9Ft6Xd+uJ+a"
        "QFqUesDFnRSqChqy0EQfkIXFajLxI2kbxELA8tY6snpMV0/ptn/MKdPg/jADf5cJSU4/iXuyLpVJ"
        "/1GBaj/ggUSe3FU3DJMdv7aUaLdLMKwXIvBdbYGnimExvlT94eGMPUmnLebWrNVVynEzcZQ15LBF"
        "iD5Oe9TnueUeJ9xCzDwWLTQe/GvRiyKxbGyWYFWYehFZVwYmVxO0Uoi96wUCi3a5VJtT6KY9YdxV"
        "tEPX77cRAgTqVDymlBaa8taymyugRqg3VHuuFb3x5EIVVMjkAGn50wdTbE5+CoHfQv0xMHPneWQn"
        "wUhCHWVLKP/604gaayH4jP+kj3LmgDrMrX6/HljU2zUmQeCgyxH9cwQbZDgqQ0MXfgX3NC0D3+Sg"
        "zcANx43igzAmfZWNdcNvAapHY00qtCT+b6cbmR0gYzvb+Crljp4yGVykIHZxLepTQgs3H1bWB9pZ"
        "YhBnBRw90A3Tq/sqhz+CeOAMyA0Miio0oZ57pDTNgmdmLozp0wvHHjLeZ81zSguue4mJuZSUYG/Z"
        "R1LjE0nhDd3IVeOxIH5BUwPCCSpaM4Acyx+v0A6YLVAYDLUdriHNOnt0dMLViRBJ1lTIwt8omZfZ"
        "hSM8cB2q9Bx4x7XU2HodIv3iTnJxhuioAjrQp08m9hNUtsmFG+T0ftRRP93SxGtfDCvmNmtlXoMN"
        "WhIwJg9Zx/QoXbIcrLokEXAJpM/PGjCfVidBZMyau263B/aI7QiLqFmkbiQ6X6B7x4nqk4NQ++r6"
        "4iENwncI9S0tUEOE1c+hxX7H2dz5LadCUbLoO+pDr0zi9WsmRSnTpXhd3HQhPr70Cm5hiudZKBhP"
        "Geomk1FVAsjxauMMGPZ9Xw5BjvM1FvmgIBjairEt4ctyJqJSnyPQOOTrEKnPE+tMlYFTOKiSlBuG"
        "YptVdY0XBciaFXWgmYTnS1PtZUaLGF0QTN2VBeHNFepk2Dj3kf6Nvk263gUCBJJjNMrfkcd00Ef9"
        "o5o29lDMPOAyFeD07y3vRbZEBTq+2Q7M7LTb6auOo2GZVLM/Evh/UAhafMs2uvNlnsD9BSl3NK8p"
        "3XmZJ3glbHdOU3REAc4WL3N8Jly4Qibpj2rUYTQ/vJolrKm8zN6gsQm2EvCfaPPP0qF4UrZRGTjR"
        "lXp78h/pqVBV4DuCFqRpJFRDrTnJy79u7M6jFisSUyojUWoYXbPwpWpV0SBh4Y+dHfzuVBd79+rr"
        "cL+MYRjC4T+DvIpktSMhan7cmeToA7RwGGUZiXzTSSTQAXET5LG6UzXdJ+h5rJJcCQkkMr5Xoq8L"
        "+bj/Dum1MnSJid5ObBGullKdUv0itEumOTJztbWf1NIozoMVltfjudz031Xt4Ekgdx0TvshHsuQy"
        "UQeV8SIn1shUnUG8mpDW45U7Q97ZJw/cYcHk29IyGqxc4JiCFxK+lScpNNmY6xitcz0G3X9Jp495"
        "P60kYDNDvZULD810o4FG2WX6DcyY2MEQgveWw/SygICf2W6ROVd65BajqDEkvA+L9RR0q419qEcV"
        "mRmHlcqev+ClXHxcqYtprA86S8oNnTmP8wdQ0Tw2U9abaCFuynnKI+mZHgNqZZOtZxsANCeKt6+U"
        "JbDF7WMWLzW7mWIt/bpfYxIzTe3ew8Tt6iPEcgd5frTXt/i14WEbS/INa57eiAEZJYSlu4kLlzvD"
        "PvjDg2oyFq4y470Pr4fIYhoKM1MsdlyKmw3PsBbo8ggUPYLU5uWGwOdGUgTReejed63phZUwRw6Y"
        "lVr7BADrv41Z/HvL1K5AV5NhKSf3edkXg+q1LBEa8WEr7XJpynYEGv6ed/oi+fHUQyQ9qfMTvcAR"
        "jI2TtiBhjD5bAqmd1OfCEFeMvJAzMo/21dJV0AHJ/smOOcjbGEorakNJwTGKpAJAZ7wuNdn2Gc/E"
        "v1I7nnZiw9rQB5RZeUtf4TycdgtUVouC3iXPRlA1F7aFd4Y+kyjr3QjlUtuSBHKDzWv7zXqtYjkx"
        "Uqwva55aF9Dv0awBm66HN1lptmnbyoeENwde9TwNrvY5lEgU7tC8/7VS1kwlfBvBg9rXfpL9vY24"
        "N7GJukJr8ZW7zXxav6pq09gE3FPNEPokGqJel5fdnk2KURsQqDBYjelqQfUBIlDzGoKjH0l+SVVE"
        "RwqibVMa9ka05+0KHhCgbHGEMAoMVhEyfuX5VJajtKLA0zQn2G1EbPJ12Mept/BKEONSHPCLaNAL"
        "zquQh2PhW5I3tCAOkIsXVELvLGyBYMHvc7XClRRaqo5fg5umZfZrCO8aLPIMBE/arkbFo0QYfAd0"
        "7vZuH3yo4q0g4/lY77Y6uthWetyiNPcej5MBJDNOR0U090FGYm+X1ooRCRgrnaRtKnGV+hy6QoPk"
        "SYXuGXFlVc8DdlbeGOibPN1QoJebb5uuDeLzuRbatKU0veUB6dUQze0r64gdssOROZttaIEeJxSF"
        "U8XYEpnOfHo+HkJFismYD5xq4tMue9fq85ozFi5Hqs1ede1QKp02ZF7/yOgxBd3dkdwN96nRahmy"
        "dSIUGTOJoSX7gNl57pKFn4a+lEhs6IME45CEXnMKC8IeseIe4jgkIafRd2yflsI1pW0MeLLDhT43"
        "QBezQ746lXS66xXHP+8pV8VBgVm9WP3p8u/VfMAA05j2fj6/YTGO/Yo7H+1NKOfnRRzPONdGhrJ7"
        "n0UkigSx3tvsmS14pB/6POmU+C8xsBZ2OfCpEb66vXjzwKFWnHXowdzImu9hKg0C5dGAPmtfPZfD"
        "jIM2N2UPh4mqZMhN7wZ+bOfldnap2olWvG2Re7chlnbh+vj9bjUC0SsQVCHi8HkL6OWRXRvYQlJh"
        "Cl2i3JdE482DUCMc20elkN4z2nKIMJBRu2BuyUDcimk8hMLhZz9SwHcajj00k7gblSJYqcHam0yO"
        "ORf+22OxBfleBLa7pcFwq888ZD/8waGjdzdsDL2FYpD5KbMgTdhE9roycZCTsn37Lr0AZ1cdkg7F"
        "CoOv76RERSLhd3in9LQ57lKqaQzIOOAI3Q0lDpGFsb0nBWe4mPGr2JWcFbE7YzFfqleX8dOjaLLV"
        "GbiA5l2ETAtvInnXA/CgMGtZjWrwor7KrO5addVTUYYse16XaCW/mtflOZEYWOWogOtRYkpi/jVr"
        "o6woC9X5VG6OdWZLRdeMdWm086MPxsVlJ/WQXVWiUFMiPU6hli4m8m+kke28lJgb/ROhUnPfMV5Z"
        "Z6DS7E4vRxiAraujH60rmrgFvk2QfVVvD07EeLwZdxIOgYBduZ6hfcPMZcK/aVdKSIVR8ppx5xqU"
        "S6PjywQ3UUd9Ix7QJuWOcQ5L+Un5kmW20pN+MsimUpedppNIj+MM4thqBTWrf+giZAWvNBooF0U2"
        "1j9l6LpzQTkssCDm62zC46dRbTqJGNoZESyMOzhOVBR4bn162n+wyjRpzd9REgaFtikkZ8y/ltQ5"
        "pHzsJU7O8JOY3qI2pYPbtj7fVT+XCvPjHr+Nys4pzFPiPSUzvqUO8C89/2ulbCxijPDWAXKKPPwD"
        "4GeHgdAZQzhT0jXrP5EYk6B2o56sa3aKafb7MpuYeghVxPKKswYV3Lk7Sk/D6yDm0kziBeJzDwpq"
        "T+A4Kd1d1bo0x1jCqDnEKAyYDDvOzovhwszkUPxLE6trotFCzwIFwG68NEYdg7Urim9kc0FUtKne"
        "Kmwz19KVwljSiJSTuuUTdXgOdZs4j1Hith3KF0vFmB04xnzsgxPMyeC3I0pv/046gqAjeCWxXbZj"
        "Vjsw5dEP8OMh9Ie4BlV8s7dQt83WRxUiOH96ZTOxo04YlwyX6KG/mIW2I3HJ6vIVOW89ZBDFGDrf"
        "Xz7ExuQLiOQyAqJaKHpWjm5zvQY8modGq0DkCev7W+hOg34sOQQUfa6f0hjjODdaBCPJ65b626I/"
        "3dDjnmFLDQfzzM8gmzvP60hcOB0+YEStVYkNy0WbWGaGwv5vhSXbXk5nVozey7RmXBS6wSMepZ7S"
        "Gg18fTCjDG8bHYByARzfqKMh8NECrtXg2Oo53SJWadkxQI4y0OGEV5MbikIx76OUSCcwXQ6sJHY8"
        "DjbL/l0zSVJPUhzemX+XyFDZxF1moMwRm+a7QK6xuPM1NoEYzrRa0VjceMXHQ6y7ZpU7V1uYiEr1"
        "pzjWxRwzxb5sEjLLHtw9Jho7MGr9IsXAFZXEXE9JGmqGjBmq9AVwzBCm+M7p1urp8GNWmFd2NQqv"
        "/0aFGwaCwaiepc7pcC7LB5JjKsAudr+m7UrhG0wXSBFZj2OecXOi89IrfSuCFDl3qkv+g6jxkvZ+"
        "Tot9zE0H+alK5wXUeYaOJ1EIQRKvAd5u433eJjYbbSSjbSZdgHdwk7wnuhpgF4vgfhX5nob+rBlp"
        "VDRCMZHY1wK6QC6iV7JhYu/hRZXXptR/25IcasxNNyhFDkFeJptJJjOSbOiDCHmfSCRPkD0YT1Ey"
        "5GaV/pr5li3VjWsOmirsgi7eXIXEB2Z3mD/dR1pJ7wryVESof4gDqCoqp2HlzE1UuOF+ARCkW7nk"
        "4CZsxu9hi6RJ0ghLmRrt0KUzhPLP7VJHaPcF+gEWjLGw6fhFix8RIBRVBW2YWQuBIFVhr/2j/7ao"
        "6h20uJ8zIXjaFzGGIpmIqNtDXSMokMqZ72PH62CVo2Hgtp9bJEDlb/Z7NPtkPxYQqIg36N89MO9n"
        "CX6c/6WnYl/Y5mQAcAacGeqC5dxS8epPnZZpy1WzrvdfZuFEix54UNDxMjOt0srunfHf10u9kaZ2"
        "D8FP68xcZy59ER/w95lnrKKCUxPSdajvJ7nkiCDvs+2skxJF3B55wxyDjcq6nwR0oxhSBeBHseFN"
        "NonlIk/Cph8MtVtmDPfSTYv7Ouy8V8aN7/EqavLlauCqmdBTtQt+xY7LMSjqL6619ebj/H2sP2QT"
        "KmXXPOGvPd4aTvUROlhsOXLBttNl50da/5iIzUWou6FS1QNwccPaQbGvTLsUtPcHV32JwSXfYmpU"
        "ZjFI7hjoWyN+H+Q3v5kE9eS9NW3K2O67nSxC9PrxS783et4i9KslaXWbDPiWr8+0pR6+oanT7pvR"
        "d0ZGw0UleIbr7ClNQl1LE4SVcFcYlaFoJn8c/9d1wPwH1W7fykPwC06DRhjL59aqkPfA8YeJUZwj"
        "/rI4isdgTjaOauwMTJq6kKa+7eugnpCd/FeAPgqGhlcVrs7hgoOeBo04fRlbuuK8IlHFYQ6M0v/E"
        "S8bNDJRP5mEUmHEU44/KkqzQt/4cvZaAYJ6FDgk9Ee6H9rTnGpY1ofUkQUJ57qOrDi1EKZQNIWjj"
        "Um1JdPCE/FviKbLttrl4sginnzx54wU2GIizWVZ9UByLut+6WvESidrN8WruPgaOLWj5/JkXJNvW"
        "fcONNyRjy1xlpmnl+vD1C+LJYMYAqoJtA7wxPIOPdz5y4kUxhJzIhgL47mH14OLJIwANMyK21wsh"
        "xJbsOijxGRMyVLhbnTGwpBwfvFwlJWVDm1hRfCdgwR1C1tHBfT/Hp9FvfU5Qo7b/cR40oa/WwrTi"
        "cp4w4TWajoY0lk5IqZjevfSQdb9Mika5vsweX7WG/XYMgcJOtUJ1DT2w1ZE+wnjGuVAjINFuALxU"
        "bizbxzlngkX/etpWoYBLUD4dUCAzdUj8Jm2vaB4pkntD+TO8YRH4TYFuJR9s6rPkKz6xzIBvUmCz"
        "OdtQIEe/Z1j3A+T4rQ+btXv1t+bkp3DwJP9ja5OuGnrs8xn0o/tupPrEzLaou+ushF+rFW4DElmj"
        "EuGOEQ1Yj3FrmkDpuffMHu938t1B6BT0D59XzkwzwdWQX7cYFfzWmMMf8HAnzifH3Lwo5CE2mNc7"
        "mSa8dIwPEFRwjMp1neV3M5A2TNA2TUEG4efXlZaZ8SwxYiR8/we8KVRlcP4rYxlagBpdE+cUiMd3"
        "xvVNGvlUe3wqX/i5O5LJMUxOWSviNTt9Rzq155aq1a5I/miVE/dbzkSHE2cskwNMAcpuL7juJ9Le"
        "XFpi/hvYVbPKz7OTAQMJ7MnOMCaG8gmUI+NUQI0wguuNYesFZDFp1xQIbJuQM4pLpDfBian2GLlg"
        "w59nQ0BvoC923DAqCWmQ9ageq7Jo95oZH8KitV7gEDI1JtHaEkWhrjoV/JFjNWPN8x9pwc673YvF"
        "Jy3HbCPiGd6spKny5aONixbeZ8Z2XWnnvy2/cKgHOiOs9nQ//QIQxZjWu+eudlkY0nmABV4rqrTR"
        "A+oyKm5qkBKpEqznOLmmM/5jA3YEFYdZ/gyMwLip/yUa7irR9wpO4ofMfGI8LWmwkyXMjtHja9R7"
        "+YRBcldkiz6JaQS/WkI28RN1fdvYf/Q3+F4dYi3DkTZOHHuql4ShnzmG4hbTSita3J3uV52lwFef"
        "YjNNmZCHwwVMZAkIblGJZpNv8ZGKqvGWXUXp8Q6JdsYBDg5SKQdnIwJobLLFJ8Qr9smn5tMLCiQz"
        "sZToMmUzVMOkh8t7Q56M5fxJFnL4vbOcYfTv/GAi/lXmMk10Uj0uyaR1Bh53Qh4v8X4i3olAHJi3"
        "/Kbixq6Xk4giwK7z2Aq5o+q5T+McHTtYghaLO3MOwbF6EjmsNiVpgokNELYw4u+tPWKlAxdkM55t"
        "ZEWdTJCo0QDYyRilfiJVcHN09Rf6CJEinNrscedeQzZ1M+EPglOoaK3Er5lmoxPuhDoi/xclR2WB"
        "yxgtD3XOJhofff8pMxWNgbZXlipNpIjQp5ovYEjZjAQ5ecrH6drhaTuh5Flix7P0SQGcNRlc8v1b"
        "rv/cmv+MSEr4aAwIJul6uwUcpLF0u9kSQ7HWdMrpTKJ43hCUFxPLsUweFOd3RMaC3ff5Fqd6/k6g"
        "tbpCRbO1mqo79FvR8fCyAASYNxvWrcCr1M78/Q2pE0jNnjJWdGg0wRdb7cEdNcpIqEhGgFoBiW33"
        "A0RFlnM8sQws/tODPODnQIU9MDl5s/NTukNmynI7iKC9SfMFMf2wig6QIloaV0ogOy+kJW2TyRiV"
        "z0sk4DwcW9DbdIVI/K4rz/zTuVK78GKyck2JN1WyK2d+LjgQ78CEEg/CjHrEUIOsoi5N4cO8OIEZ"
        "MexPv/1YJkLmgQvIApRjuHWHTQFAGoK4PP/q3xceOxbyHZ6MQu4iL3NGWMr456F707FHJxgYMoss"
        "F5UN13WtGE4h1AXpJmhcHRqOo8eAQ86hTCUJf2WONjZbEPfB92Hg00U3qNpePHpMav975BIO0++B"
        "/GqxqYUV6EZ/fjBoZwsRiuqUUK+Cnf8oztpQduHcSo/a5GBotfkbcBU3DylrUHLETvJKAYHoXqUC"
        "dNfZWk040HrCQfxLtcqmIpsPoRSFMMuLt0tWmbJZyu2jPR7sHbySmN/ScXQjrrmhVfXUovuRAqhU"
        "pPQ5+2mBQVVzlgNfwR+xyo936zmIFlFgfy/mDfIvHTZ4+8czcSaZaZp7wV0k8ARpVRbvv3vN/wHE"
        "lBWL00GkZHFEcksfkGMhUekiUMGBYrGPVcLUKmukAYqS7B00lLl4llJ3ZVd3bQFb9tDBDN0VyUj3"
        "NEYdeFKkb7J9tzY83WRWphcsOIv0qX82ZYP3oKKBJVQHEE6id4XHHr5O0tO7/GGo3L8w/5ELhxyr"
        "THUpeMpFXB75GtxKtZU8fKJ2K1nozqysv8AQ1qFrZhqDAVp9kwIpf/jzUa4YQq7pUG/l2ia2duAT"
        "Lt+KUZ701lpzFcWoyreYw+OR/TrpGCGvrAhKqEobzcgiqY8wGxgj7hezku6maV7o3q3r7DsdbVIl"
        "JFUvaT4FbmLrTJ8ITBMpTyiRwMgSJYe60M4ZP0MMSTCOr0MfAxDApr/NGxIWhAjtwBBhkKFzqLSC"
        "6x8uriTH7M4vRJY9YbfqFarSh7xlCxM03IuC4fEAYxUrHIRfx1SssfYHz6K4A8DtFtOLt5oeSrvg"
        "kd+NxxmSd/bRAksKgef1RNxQQ9kE4XyrXVqvT3zq3wIMlbAYsta0ZICrGolYsTCtEB+kPxftpsB+"
        "vOFnLF+etKgF0FqZvuJJizrryaGXZSCnZYBG68k+rCJtFJ/k7IPmB95SgBGNM/Wef6T9/KOK0sF0"
        "jyDUQWzl+YnFah1lhx9VDQrf3Ns4PmWaz4+Xy7PJ9AgzZog70EXrdqd18VW960xLT9RbUZ704MlW"
        "FEZY1Yd6AdWan+8xwYLF650BiIWGnBTAU0QVe/MQOaDWajFPWhj91kxonProrfBy9OnyH85mWiaT"
        "fMfcWZafa82BFw7E/pA9XmGYwsX0mQGyFXtC0lAvTXuSx81IrsFCyq52rYCPUv9jZUCXhoI66K2n"
        "8Du1qGPODQijh8SwKUXabOAL683ZlUHXU03cA4KJIwtITpcQ5QT9RjvyD0J9VKsxIQ5QsASKpvO8"
        "J0bFA+Qz1dzc5WwdydQjTfd64eeSvilrEyzSN82hSMdoMHM9Ji6ym3TIpY10K9lOwdT3ubDgG9sK"
        "r/huhTu0WmJoROw1Cp4Haqa/p2ZC6eqqPOxus1BDV3Uw2R1UEQmANtdmM9Zqtf0X7Ez0iEXXBORc"
        "0AghCfElT1OnsKwrhzdIOKgV5WOwyOeQOjjRvrTWA2Ki9Yt/Q72O5dsfGt664pTp9p9snoXKmxua"
        "zHRglezf9c6dH+Z3ecDJxMzF496iG0anvu3do6JpL1xKarHQQ9m97udmrALJthIONr+GdNugscXd"
        "59DnwhTbqHkGaAE/SDdjLRYzA5dWMCEgQi2+uv0mI4J4lawXwQ9kIhCE95qnFX+ZXYdssjrao/Tv"
        "GAukElyVxfyJTGSiWtsvG1C6qVNaWTpm/1ElzcMIrxA/CD2ho+ju39NKk2tJDUTv4ttRzX3DqiBt"
        "SBrwzbtbQyEcqwUnmkRGtcmxoPYklOef81qcyuDR2+17joQxmgy7t1bV3iluNgIiDJR4Dzgf17vc"
        "cw/42qsr+7WP8jED4GSDLEIS5WQX9sLXEobS2LCiZs0S/XfnnDmUJCjPn4tWDyvzGORq13Q+myk3"
        "0dIX5Ji1pd1gGEbBAjZ8FA2ec9dYcrpgy00mibwHh0up0YXFeu2PkLa66sQSNkAqQEdmvgZ4LOlX"
        "wlrHQJAU8sdSbSQpMFLqHCFAQ8UwDiiLkz7ExAdY1DeWcJSw2B0LfMN1vJP8Jck2KRfFu5Dol4IT"
        "9HkWUXBXwfu0dVexfAfs9fPWFk6uyLqa32+I6eEoAkiuH3jJxZbC68UXbthHH+TskFUZGdo5YSt/"
        "6CQl59HztZF+TkNFKIzbnJ8GYYowJ98fsKZqWiVvYsCSHej+0WZu3H1Ktpgx1oQnoT4nY2JbBVHQ"
        "CHBDCSLMHYltUvPVXDgISk+ClOgnXrXx097UKzex0lC+GKsPGpe5fWGGXQPrbfIw3S5YFrXAANem"
        "QUu0Bsc8YSSWKQr01S8iQEGpbDpWhV/YU+Y0Cj7tQhn2E7KHXQpkQUtpX7PblUa0DUqe6t61dV/j"
        "uA0oh1FYj+z3anJAPJ9rQ11hfZ0j1+1CLU4b1rzS6gIZWv5Eg4SVCxJ/80meJp2KIwScJ5zeUquH"
        "3//DYGM4/9eqLcwb0fn2BuFwb2pR8+E6ASj4QTtyop2lzzJRUPQjdWtP7xTE/foXrEdEsinCO+01"
        "GSzQcMfmkKccc+CRK0rwB/VMpRrWcUzLRYlyOiaVpuF9aQT4eTxLWVSFY61/RHjUwAZlSU7OD12n"
        "yeIZ4MgUowwYAHs5HBRMxSSidRtFN8uiZJb1kYUf5P5bxPWLPYfxGhr8LFAg0NXxMmb4S4OMdtRD"
        "yd60YGo56hTZbwn9Am875v9lKk6aHfknH/whzwtyHvHIVKvaiHzKkzf45f0dE0Eeg67kYN4gDjOE"
        "Q/NPklOMquutFUfMf8AOyh3hWHFPiiaX1nnu731p5qCNYAzHdejPJPmYZ+aQUokylN2C0UKIQN8Y"
        "OtAyBcIXH/a0FvZUd27RiTpSlRgP71xbzVr3ffdFmwOnL5dIezC533RIfKLuNl5EnIL1TGwcousB"
        "8gjHULR8U7Fx0eCm2Iw4Qi8Y++q1O53CvNTXZM/uxKE0cYAlPte8+Flt7+60A5x9Mh7zera+heOR"
        "zVBDlafW+Mf4KZ/RXXHnLWLY0HWV7qJ/feYfRFYg0jj8w3ly/XWBPW/MH1WkIoB7+c1dNgtnw5rZ"
        "q4XJ7xGQnrbnGTAg+Tf0O0cfnZC0nDBQMe+B5PGpSyD2GG9475MbCdAkeOWDWddaivyMenJgf/H1"
        "a3nRexSOb/SR9l8skfRVkaumkLhj+L+jDxOBQ6xBQKoCfJYA1ox/snhh6/zacnes5UUWyPEPWOZK"
        "sWXnWuZLwD4gUX0ScZzT85z7B13JIc3afeuJaR4iPxZKRtqFs2Q0yO8NC2ZQFdwFJSMnHHSj1dNP"
        "6wv9d/+34+rLJ29osGuiDWvRgfQU8dtQKkrSDAWuX14lkUfyOfy510+OGqGAd4uiwuLs7ObdCayQ"
        "uzsQ58zanx+QlKdepWcTiqCyl5tCisDTz+Zr1oU9hZJkO7Nf3x2yi3NApEBHzYAlkEOtbAEMvIgn"
        "jCFgtPLL+1Q/ER1G/JFLowwnMORbcb8AeU9B67wckFACS2VhNetkcsasJ7kdBiX66CRR+aMWHCrw"
        "F+pKdWe9Ukd/5XknlewGM8FYQkWVgOSmzIeVEv+TIqxC3AIff2hYWATcYCUfqZGKW95pd+4++Z6z"
        "w+XM7JJ9Lcdmu+P7OfmAtm8tZnQ5iDupjYlzf+8YWbdbAsc/9LhTX5TP0EY8O1+AkhN7eEUIRBJN"
        "mxh5AbVuV+SqlxcfIWmjvZroNn3l1+Pg5VXhsbe4e+Ui+lxNqv0c2bIuREuVyLDUn8Rx1bo4Gshz"
        "5i7tyU5I13zLzZYImZD+RgwElzwNFykUX3rN+Hmnvi22f1gVGP3S4nsTpeh67IX11Y+LgP1DJGzf"
        "ihJEi8AAyt4md7v+JqYKTUWeB0bKDIR2QzgcAhMkhhNviAz4BEZm0V2PyLTvaV0X94mIcFhV+fyF"
        "YUheX6FmzEjh2rnjU/Dg+7U9xAyy0z2FFBbt14BhLYmjZ7L77L+44e3xBRU1jwtctzs8Q4nVS9oq"
        "9EfbsULgc5ik4EXNjEMlCRpLKKGu/Cl7QhKKqpRbI6jqIVaRxU/iug8ozGZntuU1ZLT0XLid2578"
        "Zfu7Zzdl797sBIJ94yMlgH8hSIl7+x2MVuUhBgm9Dw7z1yCsmGSnWTVo+vGjCiB/FMBXqXfMQpYm"
        "NwgWHdk9p4nKTaf3ZFvpjsf0ulvezQMwY09/i+r/MPKO8mEmDNG8uufzInUzinv6kpdR8AQS6nsF"
        "3g2MflgV6W0a5XUBxCZUC5n8G0pQrd+3xe0ZtYbVqONXZ+AXtC4jZIu1SqXXR+QHWog/bivj6WRE"
        "GQf32KpLLorb1Iqyf6aBqRk2vLOLAGd5sOmiirGl3ZVZ20VHvDeNJd2xPqWYaV2CXhIABejy1I4B"
        "QCkqBWS3iNZGwmQOnyUnlAm/mv/T6Q4fHOhvm0NmDD5+8bsHJd2hPtHAMRHTrPIm4JVRCNNW3T0B"
        "jvHP9HUafyRLmB5QzSrsAcw9G44Uwz/pRquCyW3AnRvsdivs6FAy+fUTTo7GOgqdOXIA0wXQELU+"
        "R08mXD5LdXU+xszWBwQ0wJ0sJ0CrbfvxrXSSZk/jdn2POtOXq6rWdrtYt8BYP3hz7sNnBczzoFVs"
        "V0HILjy99tOHEBGXWFJtHkqVMeLxWDIIeTzJWTdypvuI27i3yNwkD2Dj/jeCJJfpRhFuuYMw7+g3"
        "9EDF9VAgGi1q3iYT5FaT5Pid+gMkm9YyG1PuTABzg95z/Zr+uxrmDvdESVSI1SDCfvizy4novvrV"
        "xEmxTIrbRtNBbJcu+J7CODuV2BI5cZgP4BpaBmeOmOeH3di5YT8q9Nf5iAsuEDuAuuYcsrDeKWOu"
        "YSH4pbDcPg+vqj69FyE79qKNcRC/7nwNCCEo1kGQ5CeXy2dbmeXkHC43eM5Amqmfss6jancW4h/l"
        "ZHk3xl8UJ2c22QMIrbmxi0L5kBVnOhqfoPrYoS57ud5xJ72mMeVHVfk6gpGuN9nU1Q/daHpXWAyc"
        "D4shiyczy0HYb415UsaRdfNQXPSuuLdXLLF6jDKWENsruPD2z5EF3Sf/0WupiPx9kgIVLqNgBxk9"
        "LHVJJ3jhpg+7zc/4FkhfTmCXJtERDbIRwdwOLKZ0BqiXApIQChZufTA7yMy6ZiGq7iGo5oFyYAx/"
        "kdOXXxOtu4Ex5Rb/dmIxMpuZvn0XbqV5jzzw/CYHshg3z1/oIGqb0iOUgecRNil5wO0NYDLQxw+Y"
        "nW3fRNnfowWx8fGXNRsAM5Zlhxe/SGanKOo3qfKI4ntX0nnrgNvsfxGbf3JX+a3pp06yc0p1mHfm"
        "zob1qoTOG3l3BrkdPdEyIAWxRRKp9XmyAwSbU7D258KAM1HjOApDUYBksZ7vcH8iIsMiub7W49cP"
        "0lT4NGRQBp9rFAmq4QZimqAvyQh92+0UN3pgyLzfkKtfAcvpTDYCKKFsAz6V2Mo0WvTmmG1A3L8J"
        "7zOCZNdKu4y6N6YDEp22zcae7BDwIZO5MncINZZgF/9wMWzxLe5iuPapklU5scNNtGjUZRa5P6C3"
        "JoX1kB6jvIpLaT/V0JuG0RMweI8dvSbwxcciFaTE0v7NWc4TVxcahHwrYqACLi5/9DdCx4NT3U4S"
        "N3WwRXe4pX9NxPF4PMnIPprBv+cDiU6+Ge8UKy6dEjc/I8qA/s7qGjH+2oEYxkSmVHLjXRP2hadm"
        "Dtiu06tu43WJzOBi3Y6b/h5ixa9ZzkOPVafhljABfH0q3K2RWS6vSDrFDt3RlC8arWb719C0nPSD"
        "u2hdWFkBuPHxAffygP/uyghvyPWrn8J9YdvmVmioh17iwzF8cgBouxKfLF2iyAUEDG3eSFe/Rjwf"
        "VtVcQGWSSBIDUVt/JAjQF4yv4rQ0rSYMwryFrmFKt3Eu1jMivi3oJxeG7xV+cfLq/K6RsYGGdBUM"
        "vqg2L9OuPfi5XdPkA9zoEGtraSXl8OU6L2H5Swf51NcfFVPmV8yisT1RxfzpbSqaJTHmqVZPpaiY"
        "DjzcKzg7I3UA8sy1lzS0OGL0iPClQakWlIskt8W5DrjB0j6wrUMvE2aDAfFneTPof+p4rcqyZHw2"
        "+osoC6uS/9ICTbIsADMat4rPhwlUS38kRVtt7nbXpufD1bIfASz5Jy2MLkQ8Itl1v2U09/YYmxXt"
        "/1jdzplL/zRSpRG4KnY/iEPoeYKcDZ06xzQ3vbjhZ7C4/p25mD5a4Pu6gNxG8kGVwwDQ76EqeGxz"
        "uG93YO54SF9MhFaRvLiJIuiHcuxkbBpKh/4gvLENP6WxmjaWqHvqFj+qINc8u0hr9k1jlur9pTP2"
        "ZuAWdceZUGhhs2GXOe+NomBK0FUCdgcTJ/NOrnbVpHaJxkOpFfmT5hlxhektUsJurgjjBUNTvhi5"
        "eqVoLHyV1EaT3YY1H52G/LchNZV5xyDSUqXTItUjsGkV2vH8ZYxDKyoVpjiDbujC0kyoonmyVA5h"
        "K9i0EWLU9PtqJBlzpUC/whGHLBAjC63OWG473E+K0HQV2dWAsfEL11cmuomckw87zZw2Rk+xqEFl"
        "U8W6TQk5Yf59M3XKth8ly9EQea9w3WFjwoVZdEAUJMQXR3yVqQT2PHg9oYXCyhH0XkLDOOB8iX7q"
        "QDFDfsVj3kKZyylKuVs0wV42uGe9Y5gUQxhQEyMbQuTOq+hWfd5X9HsaEd3W9m5Q13QNSeJEOKWd"
        "rCTcFiQ+bRvuTfk0S1s2sPOGrnPtITJCfr++QuXmkptTv7wvzWLBBKiybrVfSn2TuWdHTflkLNY1"
        "d9x5XCPbPpja4tY2BHSnSfeMQUuYVlFZw1SIoq5fMoAR/FyctMD2UBnQdPrHBe5GCs2X2gcFJCD+"
        "shljO7NEgjCe0UcjhLXDWxMdcvflQkRWlyf+oSAyXbueMuxZjgyYnI9hikavKOIR7ChRF9yhmS1L"
        "TMxx+j4qS4VF2dArndwpDi4fnz2fDzVckBaIwkHf7f7OIBBxVSTY9hEv+btMWZvm2xDO7nd2TkVF"
        "ZU3WWel67+V/2SJpEMIxWuxnZJ9aSlKSqrcVpCVxujrzp18Ftbct3c/sh0yOirl+3WETIv6wMPPX"
        "SCRJyaOYrANxFOvpZafSRBtJuie/4t5eX2chKEJnueEr/1c5+NQeyIJ5JuwoK4I2xa2CIz/e7Ilz"
        "JoDXrLErwI9DaR1QAZfH+/AsR+w55ynHjaPYMoDhlVLIVJmWT/TJbBbOIgmtD0g7+PU2i4eAsbdS"
        "/T2JMie/wIN+fYUtR3pDAIg6i5us3G6/07TXDSvX3BgaQHMX/5BlhzDhnNRLE01jp63c3O1T4H8y"
        "KoW/nnYX1d+kfyU/n4lgsxzG9LBdlPBkqDm31wKqcMpq/ISKKJebzq5AM/GTPUi83tg2y1TLRbEl"
        "cpbMCzPuGvMriLmAq/yQC0hGAM5lI0v9NQjWvPrGzQ5paNogLhb6E41wX1eMa/WEuGhI23h5hNn1"
        "+jFbFWTSiEB7YoDi2xxEleI7YEXkLQgpNXEmf6SPvAyrjTBOcseBlvxnxHC5nFUW9SBuTOfAfveo"
        "RcuKsQVNvXVu/El0JV2bu9hbUtBJJaQ+8g7R/gsmRt+/BTxpX7jrKagGWR3DGYt8b00gYVt0kxiE"
        "jG5fY8+JrPDWzpqVUG1O18tpFFgSPMytFuP5r/c7b+doWxm1363JUvkduLzZCGfQT655LwdGR+jc"
        "RhzjKdZzB4L4mgceN6fZBCdypjwxD6vkujl2lP32cc4OZ4pZOj7+Wwn+SSQbfzQOGxPdtj3Dx8Zw"
        "Q8d2NJqKFTxSeSJDfxRpMFBVkvIeM440L/IZT0L3RtX2ze9UgcAdpDJ2bMnOF90OzGA4z8KKVqJR"
        "Fb6Lc6lj/bHgXWyP4qe11EmjsW44TG0F/JkyqFRY2hgN6E+ga9lypBfxiQISuX3M2mudD8AF9rHW"
        "Q5Q33AJL22Bu8etEQzFhd7Vwa5Ne3MueN3NWhOYzHbKunINj19BUD6kJzrgkbbRH7nYMGYD4k96B"
        "tSOYzk/fI6MuhZwPrvdT1U73ltpLToNNUPH1qScN2mV/pP+2j+qneU65oDhgfzATn6H1qoSsOd/9"
        "xpEfWbJhz69Kd9QcSAk79R63/6t/gsPu/37Qmkf9rm9eh/CZWtYY9NH7F4nl9pScrazzJKfuDhBy"
        "DKDbFch+xjE8wTK20rCFntCbVFRrPpaf5dmIeG5GmyLhnC9J0iiysd/Q7Ur9cD5Zu6gXOF/+Cbo7"
        "M6JecwAAV5r8dE7uz/LJc7I7zshC4DnaUZ8bXFWiMF8YAqVqK+17UTRZjJYWAEP2iNgfOX8OTaDg"
        "Tn2sOyH0PmOu7eIrpQ2kO3kPqS2of67GtJOtp4U9QnUBNyXJU1Bsz8xYTsKIDuQauKlfiF8+J3Q/"
        "pV1Y63qnszZlFbK6L+YRrdP++kBHKT507Xr27Zs4jlexN/ftsfCT0EHGt+3MgVR/dWbk0r8FYNpy"
        "t2HA5E+9OXcuVckzYDXn7V3PUfKyOGGBqYgZBapMbTwWGY8+stDaBfdjxG9qQqT8bEVtCUudekIR"
        "9mawBPet7Q6Aco6yzDwOJElFezRHqVDwYDJHuQMUgIl9myKcDSqMxWSgSJy8R7tvDIsjxuGhKbfJ"
        "kD9u8KlnZuJgRK4ZPAqSVkimfqQZRzeFRtDddHULSRgPvSr56ZUt8EC3zU1roeberm1KUD5qvw/F"
        "oCUHDiVwWM6vUYlI04R7r8tOZY1FmIsAPo9Ao5k5Q9i4LBJKuF7LxV1xxMCpH9rfzwL3jE2EmDja"
        "vjEu0sV7Eke5iBKfzwAmDi+iNTMBTYe7uxjZlYVoPQCJ23iktgN4wn+E8xxJt6dVZnA7mas+dNHb"
        "T47dsLBB5MeLCuun58mW+FqLQgND+9w7XrwN0MeL7yRowbO7c8IVo/beJ7gs7S2lKbzpMW8+8XD0"
        "/oDAiTHXvg2iiyINX+TlLJDjptOxfWWKu6esbQUvu0pwV0EvdS9uMAoBpGtODUSSOMREx55r8QNY"
        "Pql0ed+w7l7THONBD2dCIjkXoZpR8iDao9gasKIgdFC5ftRjKnSPkyqSxZ7yaFouBGwIhsQ5HAZ0"
        "DHbVRKmn9Dd8uBDIAtH06OkX0uH+GCgCSBmu3FiEN9OFN4pCTqkL9hHdHJLMd9D58XugPKq4rSMJ"
        "qW3rXvrEVgDYFlyn5PUrmZNrUGUXNPPaGXcm/9b3CBTiaIm1Iu912eGCHi1jHPRHZlklxVXMFYxt"
        "bIiukOJrsDqVDK3NplxwKFIRLxk5BiCIWuFv7sw7WhtrOgzjQz7ucFZM5/q5R6RRDDqnGSr4b5kJ"
        "1r6AEztOExAPCxEYd1UPBkcS3dwe0Spj39G84ExZtgBeT5CnKsSL8UkHZytCn8c3m/EeDm41rhRM"
        "HJGQz+xhxGLkmkUIQ7/bU68JmZDpYOBz72xGugVHMJk2FqSBS6Mh/faFP3LJMM1FYof5q+E2jc/K"
        "iQyizdX/WgVRG+HSXzRIgo+sKKzAUc96Tmz4Kvo7UMq35MNgRFlAzSPg4/5Mb3TwDDtammHA8NDY"
        "y30fJOZ3sMRH9Ze40JXCTd25LXplE/q9FFXAx/lKOPSuy7wiw4DBg2nSPeVJNcz5Nz4MnhOu2rCh"
        "lW9+G6tc5/o4mhJdm/cas/vICcFST1dIsgI33S5q14G5lsyvHve91CFRquzFKj3HeeyLR0NjWFM7"
        "GZSOXMuu3pRNZ9FY5sFDiRc1lphSBsdaJ1rEVRRiILn6dbMdUvCWDVlwf8T9YYT3IWiNwz9z95WX"
        "IsWVrfT4WZ4mEKFW8oJCh/7MXxDjTniyC7T2zYYmFCXE9iZbPqUnqJZAudkqzQjeCDGTfHLGWpgY"
        "pu0Snwf+ExJUo/NNSXtR+pUm9IYuE7KAB9KdGwNCExIhxvjahMV+14DJ8Y7Eo2i/+KajLhMAjvmm"
        "BqZsGVhZhXf7c4c+XRS2DaWC28oanhyWxNTpvuUSjj2DWbHtzBJF1KwUsmMX2lfZ2S78p2z0SO05"
        "GBJLLJ4khS0ifpD+Ql3yWDE="};
static const Fixture kFixture7 = {
    "big", "o=2:mem=256k", 2u, 262144u, 201024ull,
        "AGMOLwlpmktJiZGqHthuKhyloOwvaZtNaYjuEyD2nD0lU9vcPlW8vRp2E4VUBy1fkgsJFURfeqi5"
        "yEvCKqWM7iGep1GS7IfR9orTiz2CbRT6h1w2cv+vCWClpI2U8dLeOtFWFj0SDxQ1FzvPjs7Hh8gr"
        "PSGZDtxb/BOk+0aToltJ0y50pvKim+xZGrziY7u8kV/PZGSscgATm0oSlmmGW33NKwR7FaD2FWq5"
        "okRnfMbFVYZYW7h/8FkA+aE5wKMbq4+5I9htKf02NWp2Y1I9rWP8vR1ddI5MQfCcgr81Sxr5N/Fa"
        "XkTKjlcAamaSzTcX573fGVu8ppb5OMCNVOsdvjqsadXDF96RHJXNdCd6hEgpon3yjxUcyWA7WrS0"
        "/t8aFVvNQmJNm3Rkx+mbun8P4HBulnCtdezJpMdg1JdlOuUJPRmCFjR5tj8C/0OdgE26WZ6Wb5Wy"
        "19RE4rLN80I+6mAnRHLG5GCNpcDikclVHS8ZAkcOH3HQGjiG9yiTnRH3frTECw6gcvxuXocq/K3n"
        "885dAlLxI0VI0XZTff7dZEGfZBkijubY0e2MCZXiBJyXKLxTELyzBaz2lglAqiSEC1u7cqk0/2Ry"
        "v8S1ZgFZGhdlt58y0JIkQ/9qoPJS/CiazpVt/R7/AA2v7qhFXBLuX/wnxzD7MBRYX0kWCMFeVK2A"
        "DrasOT7YGF9pDeKVeRFU3Kh6B5wamaEnoXwMB720IaqZ2XSdzOM3nsTHyz0wSxonQny9yCfpGR7P"
        "QBY60mjLxzeoFTu3ZMyehp9t+9P2gSoq3MmWfUUWhcBFisyK6GuLiGEDlk0GKkC4kv36Vx7OiuAr"
        "5Pzd7Dm/dENY6kiXhqMe1JhqlO35zHREFzEWOcNAmH7uxG0TClqjGOiKINZ8lAZi//3IioJ68Q3Q"
        "oIL8RkwYsknnDurwzA2za8sY2GHKHzj1a79ii+u3tkRG6UIrvcMvJGoUHKgH0lPmkSLQi8oD2b21"
        "SL0qLTjFwKn9qXKLy43W389e2tE6DrvPmYfckiVKHXU0WcSZdWkIy/oSTzRirmZ7H1g3nUDb1KU2"
        "t0u1M7EOsNfRwLtJ3zzcAvSsYgWKyrQhjarjKmad6AVFHH5yu7BcOuLCL8oPCOtItsYYYppvEyI7"
        "iNh6YxY4ZjYQpG0rwRHbKAzdJdehjydCs+MIYDo82S8VzWHJvICzDUlh8Wl7ZkteEdVcBr7YnuI0"
        "9KkAs34vbRI6V8uu17cUaODAqokVD8iQm7N6xieNOKSxt2oDVgvLCFiHNz3qm3UKJSHRruqikFEb"
        "xNbh0lLJZaF6xR4XtDb6LJAH1iGc+Pt8TBDjT4uLWZWTgSFV70sNeYIKOrCzL41VGfAOquSO7E+i"
        "Czk/HfLg+qeURxdFwHZv3b6Jtxgp/ajVhdpeob+RplL9iARLVRHWpQ4vbUIk2OpvZ2PokEKYsNxi"
        "hWo7v7rO8ltNGazaplL3zztMMpJRPt5Eua6WXxcSL5dHRdx1XSjDmr2fGyexnW4+wiGOhFOyPTT6"
        "Y3AzTDSbmhH+jlsVE3LxVZoyuoHEdloGhRlSA2+a4OuQQcbzejPMAMiHrrP7gKfbuAGUqRAUWi2M"
        "s4MjdPPKzAWdT09Yd6hVJJOPirAN7VKKtFO1r2+Jful9QerE5nXR4l9P2ETEt6GpNqw7fjOQmKbv"
        "DjCaFveQFUOlYDOow7HFI+07ciX/EF/0yn5dc9VuIwx9iUUMOG2Ut3SSIk6in1v99dWi2uGbPuuu"
        "vKe5jm2TjNDrMsdGj+k7viyhS2FfoOckXmo/V2ezGCa0lMUb10w20nKcnZoTHykc8tH8zi7cwf0s"
        "IZjgI+yjzl47Do+Ij2rl0C+nEBKI5Avu2nWY1fj2z5qt/Uc4NmS6w4u146ObkIdpUw6nZcqGH42R"
        "o5BhbDu4RzozXoKqThbBxzV8LumwE1t4AoZKIakPYtJn2O7e8vUTZnRCMaDljFNSsk/Jz5349554"
        "cBzBInUow/7dk0Uz/Mi0zfTPW5Vu64V+XwSCLsYh+HxwAJhGlAlHBN8pX180tblAB30teV3NfTFn"
        "HEui8bkXcqr8ljs2HJPf3eibDzQbmV2XHz3yiTgiq8E/FpNjTezC0JjKqQf7EuqqD3zgotecOWCF"
        "VB+SJYgpC/guEMY3vIP5EncOukPbO5VPfu9N81eFOXqd+BI3QXGL5jW2GOTufkI7z4oDOc0xEVdW"
        "6yeYXhqh4mOQVQfLgsbQbEGkSONDu6zviGtLM9FGH6WhR9d3T3wtmU5cHcgmpXRk1i8mKsP96U4j"
        "wQ9rNV0F/ctdzQXjT6Eb+UoX/4yWNLl3ps8kvc3ZWDtJMCiOeIlraPX1bLr/daixd1FFyUSAijw7"
        "ZC8T00a5uFm23Brs4xENyWrcvc/DNMZeeaLnX8cBYT7tDrBSO3CgPSNrQaqlLWqFB3ybYTM+LG3E"
        "NUWlT/bI9UAVYmrzx3g9cs6qW1Bp1skvjyTA/XcBjFEBTthAROzpNteHm4ejdDmom/P//5XEd4Y3"
        "JnCQ6OizNX50Y9uRH4m6xJmUv90n5hqB87akE9LHeGe+gF1qrAwdRLE/ohsFNEgl8hB6lxghmoww"
        "NN4pbH36kZofIXfKyDLoo5lj2TR7FNfCnElwf4+VUtxvThhCmlzQwc7py6sTiXtzvRWCzacfK/4o"
        "Ysujjitgdw5Fd507FN2aaEs07sTCZ7NUo1f45afeqHwSxP3y08vxKZf9YBtiMi0HoI1X+KCaiW3H"
        "BRTNzv8VeSYvcSITizMqkUDUza6yvnLRuweFhwlzxyGK7B6JZVMYIqoyKMXZYcXw07g2ahzSEC74"
        "P6u8tfhnPtGWNidjPfH8DhRr6f0a4cAljeW/M/zV0kQ5fY4h41BVrGn5lKZaOXXkpi+u6CfeeCp7"
        "gGla3wfzayBvLGshoehHqV0EPsxpcEnrR10EzZ82kV5qr3k1Yy3D+8dplpYnIG5pYtzrFMDMHfpB"
        "MS2gGpO/jK5VKRoE+m4FXVaAFljMg85yyQfKCcFKuUzw/5ccJjFkpj5HaOFFmlNy1yxUG0XjiKcn"
        "yJTufg6/vvDnQxAhRkMReB+djhF5ju+ZY8zCn8WulCn2WQHL+unZJaBg4ANVmVJ7T6OCVdvjs7Oh"
        "bHw/jLrtrqMog1gmd4hIrhbH979bAMZjHvbwYNaEWMeo/Q06Iw3cPLGHhkbcoKnETvbsqHRFsthl"
        "HVYX21gYVI4ewuvQ2DmtewsRTQp+QzUEpjORymg+bFFyMC9idKY2g/JvLdsk8zpSNndG+s0KMg5O"
        "FTZK7LgWQDoqXRRte4DO37uBqvk7GSGJ5SULiWyuW+iU0CuVf7zppDAw/Tfb8WSDfW0LQt2RAYTR"
        "KsgYzpz/H0o28Q0cGFauqSzCWfEM2K8f7ZWY+Pzllv8l6eNDh0Hj7hT9AyDnI1xFkfqc8NqCNTf6"
        "SJuWeV6KMsu1WiEMcL+2U2PZsVF6Or5SHUHRxWP2HvREQUaKHNDcBa4S9p3xKzOua3V2tSjBdWOe"
        "tn2StNIqlMf+7EwAqkqEN+XDSA2HIO6/EEJ3IlriTj5IwjWY18hnynwHiPAlRNtFoG96nshjvBK2"
        "diATL4PwvjnzD4rAb+HUFTtIeS4OBdLfJZIPd72txp4ogF4JF3qKZh1uCs96DdfRMnKmiG800kf3"
        "1dm853picvfx0kXla0kEx2GtT6C2YcY634YnjqjA0M3OpupC4m55n1ciWoTQ1gFdf0aLydbUcWXb"
        "rvbd5pW8aAdGHLzxHGhvOPavuab1MOpotXMYaUlpAs7q9gTTDb+Sh20r4Bume7V7/l2lfPzUwJ6N"
        "zdcr4U/dn+5E/z4NnVuP0V4SrLthQFoK/BsCOmqxmvyHugXCB/bWlUXNOxe1dmIDY9RfoH53y3MN"
        "dYzO4K/ZA5LKD/gKzKn1e84ARTBrUUx14Pc5frhYHxd0mPX80WpaC6GK7J75AWdppjm+uMBFAhPt"
        "1Iwu2Q0zW+cpTA01885+FjAos3bmdzU8ck0ndvLBj9uFoz3D+r8a5TDKqept+QKizBQIeO2yJYwV"
        "Xn0hfLgAPO2NOWgKtfLdR4iTETRhQPzQyvvBEyPW92JqnVl2eHy9f2DmvPqOaVMIK9AqBXQbF5+c"
        "1FNpPkqAzo/T7WHJkHoNEw5XrfsneL3R1J1gZxOdc3zZW8dLtfaEoscCJgurbM9LzAaxDNkU+SjY"
        "inb0d8PZjw718zzi0jBt+tkkkU1yLF05K7rIaNQybV7GcF1qJcwHlsEbVujlMcovAnU8w6nAl+Un"
        "mjii0jAmC+Ai65180kHkPiYchT7SJIrx19a1MHDghJyTX4RmuNZULOp8x+aXQrmTFLSQ8kXU9Tnk"
        "zeVgpaqfGTAkOAtEiH7qEYfXXW5H+nThn6e2E33ZvjICIXKjeIsJTgS5dVqCs9SF9NJjLUNQLZhI"
        "BBLDrCdFOSn9+Z2rknBOCk51y+dUwlsu01mECpykbAliAZC4B9jJfOcXBOxTI/8/JMHZBBDzwi1K"
        "mYIqbTIeYQyxutBQ52BB+FdrdFu34aX4oyXlJlDImM1By5qM7Q/QParBqoZH8/owgbQRg4QaOba/"
        "swogPp/SU66NgGczzmgICPwFM3pFGOyciFmURdnRLjDNcQas7GYZQzXrYTDxq2JX+yznjL/99+r3"
        "RsKiGc4mifxawZfXruo4b4RlpCpAMBG3S7tLHqWg6qKPlcWQ7kO9C7G3RIuP+MDCTNsRb79CcQ3i"
        "1L2fO0TWiYe9/PFbqj6FtwDnhYvVLbapuD5y+/41hpMrsj56qm1GD+7Xgjj37bfmnaOSwgPwIfO1"
        "Dh4a+7PpBcYeTR6ccTQqLBUU0bPuCZb79TkVJw+6t8rWbzfvlc4O6Om0ly8uEx4dCbnyVZ9o/VUr"
        "A/RH1UI9MySBdAX6KJU33LrFzE9rdUYUrsKUsn5adVOKf459+ubpQ5XYA9ZjDvN7mFfYdss+Zv+8"
        "mtwxplXOKLn5StpN8K8rsY2tXWlh0UbgEdYdZbOXP91BYmBSlhMYdeo8mxnNRvs7nncRssbi4KhG"
        "Pnt0vZWuHL6UiIxmHv4UtKT8wdWPzygH0K0l4Z64o8Hp3eyRlgPbBNIEL15Q4WCO0mgywYk6Tp6b"
        "FDPi9GbY/3DzGmP7Qfl4J8+W2q/goxaiEZHjML6FWwin1TSoqTS3L1rdCPR2YIkYlumiqyvKanjr"
        "LUI1Qx8hc83mkNg47nErF1XLAKF/UB9eGMrhCW4C6+bOlZQWuIv6Ym9LqOMgdwptdyNPcBygCNYU"
        "aAi2cwNxPpIiUqy+wmRau5Y1evO2wKpbuC9gfI1kFb7cBxknkgVIxn3qD3XlzAVNXTmpIJvUmi6o"
        "OiYtQmYQN8457U2POUJfW34I6WCFIxDUH3ShdY15QP67JxIENyF/p/Y8rl9RLuh8k0RUdQCRZx5p"
        "RgnxhLzOl6Vb3YoIRziB4zCQUXZQSd8mPc52Yg0cPx2KyC94jpMigmKxgyz7cXwpWDtDLaS/V4fp"
        "GNKU8YqgoPDC1XgZC9Qd1Vm5W8xRI7CZTMmzWZbUaBhgrb2PRKnG/fiByHXQI0N2lT5D01pGcO0S"
        "d4G7bpGWxxhBfhaYU2BKtIgK1+1S0nYI/neG2jPLMdUasjPybBkbPNw27s03LCxhZtjTc2rqHmCw"
        "MkO+u1cAhUTt+oOKbJXMigpgf8Sap+D1bB5viLcFwstL7FSGti87uaJMA4B6Q+rClxjOOIDJlfRL"
        "phwCWXSSsD0097nHyEZrxNRQT9JFXt2ZyV5odhJYYbctaaO3zo4nJtD2dhjFPF5TjI9O69W7Q7se"
        "G++YhquzRkYzkQUbJC1Ok9wSNsXQwJr2y/Y3pOib1enIQns1mp/mqif5ifDI5uDGcANTDmaRuZl+"
        "LcACUBiObVd5epbeYt3GZ+/MmQfvEIYtawTb8FheZ3jFhth4wCCmT3iQmIEWPd+jBkNVXYT34EoH"
        "qwxep65Ml3MBE2yf5HLUfieF65JkGPjJxIpm+dnJ7IqqE5PCkJCZl1FDetR4Dig0nhKXlRH6i0FF"
        "ehUKmrlZTEFqLmKYw1Ek74q2/yL9k3NLXNN6SM7ZeRdYQZESJvov0zhWCKUuJnODKwvlduyhgYTX"
        "/ku7NlVYhk2afHV5FyJzqY67PkgQp8lO2v1EdenuqEXdXPgMM8Z9iSrQAul2i+DAcDPM+vkvHCxP"
        "u+IvCW/q93Xkp/pxcNJXGMTQb9SIyKjYynAXZi8Z105f41bht/LwMa4iyryXQsdSOct5RCXVsG/n"
        "Ypl9Z6cMCe7QhQbAg0G/vFK1Gg6SroMfXa53BjfE65GGYShi+jjkzY7Y2urH1hHFjetg1wS80tic"
        "oJxmMmJSsnGLMHv8kD6bBUwWwMbHd+gROfoyVzu/3+xaOs178OjIaRc2HHTPQkMgkIkY3pUbepXN"
        "sv7dONPpJsWxV/shkaOJMrLOc2obeyrtbmgxl+sYydUlyrJ4OGNB/DtxmFk82xqdfZyUF+/KbsQJ"
        "7rTYK7kAwZSn8L58pbvgidVb36ZhwJO5+d+r610SP/anLzBVitG06YL/H0TWxNv3qeLkD50Gqrv0"
        "thxV7rYzxZMI6SIaW3MBR6R8ElKBG0dPUIgqZ2D9ZMmhhtz8WH4OfLpgxdyAuXFfuqYH9WJXjrbh"
        "n4nlmfhIjwYldvtUl7L/BZFQkzV1a1V2Yt3viFN/HpfFKkoYcfbPbFB7VUUrxkAAnggh1NDLX7l/"
        "Wf7fF6asxIR1m/SdboFid7yqHAWFTz9ZvE9u7QvmmFIfKcxJMAxrxkCeO6oUDoPEu8GxX7d9sOku"
        "D/TGcWEN7+ttxyjxUN9t6rNZJ6tCVRUEaoPhiCnZfxbAjucyiCribHNsDWqdSMJcj5iJtAW8J8+5"
        "DjjWOf/3CltMqGb0GSE0/tI1J1Y49INZVdkJ6dp27CfLWP/CzL2DWofmjmInDQ8KQjC7ZzWcSfMe"
        "fSU2p/B+HuFivIF/+3PGvrtu4PXBKFW4Qpyjm0aB8Z9SGJnvPD/NbOuVycEl/6IZ/qmTFB7F0R2H"
        "B8J8KfR/Bc2IPgLIb0v/VWEIaQL1vz+N3KJsbLvPrGACFYreJRujBppJeGS1aKdM2if0BygRaz55"
        "aiUXggF2Z4W7BABePX3t/3BHs8GGHtEmK1lj0Jv4CJuZMiFUZdBrbFJH84b8FuzSEZnT4DQDS0Q+"
        "eQemozEyyzxtaxPu8x0Ll1YpbU7V7wzXUKts6hUVRJpxdczQNp//0bGZZl8oCQBAY3FsdqOtc5AX"
        "6xPIrbM964+Rbg/WO0B6EXHDpMzqn8TI8spMXz8tpZUKXmIPvjJ3YZw83we/nfZ4kXf7Ex4V2S2x"
        "Kt9wW6oiUOcV1Qic/LvocLVPe53VdqxxYptfV+709j5e6OpPZZGi3JY5H2suEsArHDoMeD4VENzA"
        "AGkJQ7AsPD+qZ++4MLe4CMgcJZUXnzfjQpwZkO2ZfhWjRxXmK/IN5cYYnhsmNgylO4G4+kU12fnz"
        "6WfCObfVu+iT8YkYR5ci/Zg+5TATNLMRPOTGkU/J9x65gaQw6fFvXRFh7hv3HjOinQRRGvMiOccH"
        "bPnWNrpsqe2x21SD/fjNuC0W1sBDVg2/hiDmFA5+U40QO/XmiAYs16IVpUnPfLpV8Yhwr3cqPrpk"
        "WYvDDfgNUQCIVdQbT7DTFDrFzWpEETRmbZLLcWW/lZKSIkQJNRR3jHM9INKXArT6KMIcM85qbVg1"
        "Or2/VDVwlLAaHn3ixCuSDDSU09YN4TrPIb0sWd4ClpTD08Mmzuq2VG8pbaeUCAfLXgMVH5AQ5uCp"
        "CPEHBvgrErz+NFKnL0OTzmBbsg0/F1AR1OxVjjocbKtC5yYkLdlwNwwd7HBIJP/hyuYiOeUUvZcW"
        "wz1SFZUDtqcS3OfxcsqKv+5Fs5EzxsN4efsRXlJRHnvxhON945yMde4DGghbn+KbiQMTkzZFCQUK"
        "FUSndc0E8LbkKOdKtLID3UAFXIaNJTcqKiiX5f8b+q2AuzoVB+fOdiBbWuXGOorPPSFwIWkuQAOk"
        "Ji7vm8WOTHpgAhAD9G8kFWNSZ+v2axVZnaw6/ZwAGvhOT466Pbyw1WNxiEQOHWTyRfZz3J7brtAN"
        "60FBjQYPxqIvw1j75mI7I0jkrhigcQmhxDpoe6/SJ3HBrtmwdLU0HYYcEREu8wNbGfDNPC1kelDQ"
        "ln0hrg0xFQBalAIBbJm9h3tCR77AGTLy0BOA0AF5acQfhRolRUbjAXnYs9ez5T4YkXeba7Idii1W"
        "hkaslgp4bD1hhEL4hAc35AzU25qWAtIKuhKidSV+e5tkQH7yS3iW6+qgypDRiWoTYti1ZN75Fvup"
        "vf4jnnU0ctm+4h3FI2Cz3CJMVCQF2oqG8CH6UPzTDIbrRFYP5oov6yHYtF2kPZyRLzwr5eooxFLj"
        "x4DL75lmB40hdNwMMDDsZhF6BhGPgq32v1Onsky4X6LaWXxaepy3B8l9fjK/DwkJ11lgNDjbth59"
        "/aZxXGsfOYTwYo2K0ny3MJb379aI6NTaw3m+xAzDs+GgGlB9Gh2mV1swi6lTKMbNEiI2oApFzztK"
        "EmIohIOFSqInnB1ajo+Udbw/VwlqA5hN73HL0pXyikoESt5bOXUfpmf2Apx77MQqNE6MTncGUbhq"
        "UJZRLEePvj63hIf+Q5eUjx0x+0QQ6AcEAK7xdDc1M2e55GAmhwcYtw8d7yeJK4OcBMyrTnWc597H"
        "wV8OmNtY8bxl2C24ja7AHn8BctZywjNVz68GmLdN0hCpvXlRupReVvtJh47Ykoxo1Y1ndbXoCzxM"
        "K1OUbJFdnV/oNd0ln212b1APpflQdhs5qONea9HJSNlJepGWzAuZwBXZiCuXB5MHvnvnXdTxk1oQ"
        "YCDXIm1Fk99RY54jq1BO+FfWQcck3ls3Zt3DBXv1JWJBO7DEyBYgfoiu2r/PCvs2+AU5tfQ/WTLV"
        "22l+qwGwDrbBuNyPquSe7qX4iE7B532GrzKJC6iPYh1PjaORlSDa+/3VdsZ++V2cx3tzj0Y6LhkI"
        "KGafG1JWRfpxYnYe5dZ5Xu+1LPhFtU1G12x5txyuCPyy7yzjUGeuqHSnQaIJtNSWPz3kDyRRnIJU"
        "YbBDiEPPRSBN4zDsx0/3GiJcxhsrZbYAcen9c8zwozeznAn83CXswIH2GHx3Z2XYHbEPbDvuWCDs"
        "iGWlqcURe/Rwc1GW6PGpo3Ow5682w1u0f0wN4BInt86eG7Qo3hQKlWNw+DFKFzEIe7oOlNowbtc8"
        "X7o5bioQ2jW2y2Vkp/OjtTu7xk8s3jPbhyjfI6w8rYtBYzo6tpSQY2LLjYmvQw6ma5f0k371W5Eb"
        "tlLoGvUR6vbqq/KWAZihW8+ZPb0rVXLKHdViu7i93YxZ6XHIRP+tJaQUMnfPdyJo45Eba0ndVD0m"
        "EkJA9BvKsr16UBm4R9OdzuLej2JKGV7yZZJhPSoAN03qq3Di7IfIYVtjGH2XYQwjdM8xGoPr5y8B"
        "5Xt68EaEWxP/dxxv1c50cb61RilWdnKZ6CVdQQhTSmmQlyOg5yVTuJcBSG4ZJ+OAIZlF3d4v+wQ3"
        "7D0SrHMQmRnOI+lcSEixegAeP3FyjqRgdRuw8pkwsMs5YWz/s3aTSwlhQK37I/VbchgW5N2B7E/W"
        "PMWEWUE143tC4nWS5Ve9EsfrVbz/Wy0VWpXABB+QF1imrjKpxld6Ouz6S3twHfASl2xf5Bx891Xa"
        "ki5seMxzLn9cG/z39nmIrTbrNW9E6vX7xcUxafYSNCU3Nuod4zA9zWA7505MzUJ3lFCKDHsafrRt"
        "R0T9i+yfrvyN6oVm6QNVXeNtM/ADiyy+X0V7IU+O8sAIntdE7yrgbQNeh7EVFjlZFESXfv09QpNO"
        "mgtg/bBPRH6wi7px1B+KAP4zywCBJqLN2DbAlkNcO7Yme954E4m20t0p+VYeQiaONCnUm6rZx27+"
        "SA9uD//tZWLoI409/EEUPUqMd4B2AdKiavkjkNYd0JvLogQc1gS2P+IdcAzKuzQBV/ZsrmVmDGhH"
        "q9POQHl+hmjvnMrB40NrnbWHdC/K1LY1qtl+DRDp8ptxYgYyxtQfaWFWM7ktEJX0DAAkV+MJGHRj"
        "0vQ1pF1MeiAUqQzdFITf9JnaS1PqJLMw2bUDgqP7Rcx8ZmZjEuqi4ZNTe9hYw0A54SHiT4BzNnp5"
        "FS3VFFe3h47sigYJnZG2aFRTIceNYuaskrB9bM/KXzXmcv5CabVBwqMHIUu6IxVC/jFuagrroGqc"
        "9+2BJ9Bf0lnOq2z5jN5P0sX0VRvB9F8faLQqm6utWQMXQyJGotIKv/qEFJeflKvfXeoe5xK+IuYO"
        "h6kVejouSDyOyZXxcu3lt/cCuE6BB1/kNkt86lda3N7sQbEyDSdrHj4roE6bO2vY53gbfr0AV3dX"
        "MCKKSu5OxhKU2O7F3M5YGpWibKUx6Nlx8Zm9M/D9mCVKV9DG0l/m9iUQOTuI0U08VIb1STSAFVCN"
        "fdMU96WSTrzTTkoH6WCP9Bep20kpubeUXwRAotnJTyHLTNM1MAzsKg/bYhgDEhBG7p7abVD6gClU"
        "BynDDRLfkrE7UPl5sqqGBkNFA+W1Ydb0cLPAQ12V+Yh19cXEGqx/J/7bdNKiYCX04z7G3yOfGpwB"
        "a644+3XHCTFZqX0ZvhWwTuPhn+be5NNpemzwenvUc6ooLXpDLgf4bGwrvo/BRzWHFJU+ECRlKldr"
        "TzGHsZ7SsgsdmEyoOnK+V9KPB31oVV9W45AJS2LNPjLC2GzXznVwbR/AxDWZNb1+fS1xbwjtmv0+"
        "N3e65GiLPDK8E0ZDZMB4lzvtRQKlVyWYjS4EGmuSiUzHXHqXd0RRjLM82bVcMGNZm+luyk256zzc"
        "AZ2O0Xllmv4aQHtASNDAufx5ePrGaeSnIypGZAn+bPvIpv0bAPfHQx0XdXVdn257/zsjqgMOIXpX"
        "YR5ncvk80sMmN7qIqE0jgf6JDnEVhB6M+1iEnF3fiHJtYcti5LSZ17ws90dBTiNiTpOXeD9mwG5r"
        "+DKvZxrPgve19/vUt7XHFboyhYeqNJmVaYp0EG3L7tTEeHnAwQ2rOOCuawRd5212pvfWzFOcrywf"
        "ERUaNwIbRanhTUjMT07L2ITIQTLkP7f7yioDDo/HsinMJS4jCVLXZDfJOwpBB0H8RDIjK5ZSKqT7"
        "5Q9/HkkGJhaTXwm5a66dkCKRbu8eNe2y6kC1yTVUa1dENX6ogm87xXZmVE3qs2Kk2wAE/szZg1s0"
        "s+4oNPAGsnT2dwCzT61Lof7UB+YNqIYeqosYL9XUTT/Rix6oSzC6k/3kap07uYI6EZk+ayYPZhdJ"
        "BWEetCp/9gPhja1/drPqYODGuOO4bgrFO5Wry6Wv9pmVcI3L0xNO8eo4OFVTGE+FwupW0uQQ39LA"
        "Sug6wky/NRhOiUJeLV69dqSN3Q4ver+8IDDB+t+3NNqFiUcvCd6eCppIlv8h/ePe47uQks5Wcaz/"
        "OaewWJZdCW9pcRB5moUOxjc4OSncDJzpnT4o93h8ijylPaP6mPjjqQYkDyrOZ+c69fr3veaa17Q4"
        "z4H1g6vYVEYGw6zzenfuyKw7X8xNIlA7Umjnjui0F6POzN8EfHNk628OUumptibX1OieqfXsl2gP"
        "D+eHSj6qE2EEEuwZCW3TE5gsyWJlsGoeoZEbdImgUH4FYmF22oCZ/C20rHoo7Zct71o/V8jJtuuX"
        "XQnFlg8d/J/xXqkdc/YI1VQxLozK7P8XxT4F9RAU+bAdBSO2RmwA8b2TvxiFyX7lC9Gwbzcaxzce"
        "hSVVrmc28at0KEWG1+UkdhR8vsBSFwOL4Sf82cvFQN/XnCN+lV57QQoAds17ZTSgspskwAA+5CoO"
        "ELgr/rW/0dgvClA4/6uRqz0bvKE7oCEM43lBeEQnIpCGWT8uaADC14iAviPsN3bgBL/f8GfKmTag"
        "dyENIMw+GUNRyN1DVRoDvaIhxmGCQhjswBjTKxxfF3YZoth0Lm+dzTAn9mIMfrsR9xHGpNN6XY0f"
        "WN8aSG2YccKSqa1MUkgqe/bb30jeBInsduTVPosxyHL5ZOlA42pA+4bCrMLVhvmimwUUHzE8gLMg"
        "f7/FXM8+zEDGLCCv/UryF174HRvbepdSJR1LoEQ3OsvW6yxdprp0CMua7HBna5+LdkokS5mAcr2X"
        "afLlRtQA0AdQwefUryonhlFuVsejTqLvfNu5l92pSImYGLJ+0iPiaptIEds16GYn3vch1SyTk8vM"
        "4+KsUe7zHYXoJ0UzNW40YFCdfrqOO0irhEImSDx+VopfI82sxEJxfHfuiuYnfMZIgaAy3TG5OWMK"
        "Rruy5gsqBieZoibThYyqa1++41yFwkUgQGKULiH7LDoQ9OK+PfR9+M0RS6pY+P0qDQ7+4xEYQbvK"
        "wTk0WId0qPop+YdWRCgmTQuq1i/J4rmK3h4pCboKMcgPUcI1BiptzQwD8fE17GnVe2xcPD8TSMde"
        "LEcXMHyFeUsMYnzW4p4qeAE5dxCrw5q419l6QSJS7e22O8EwNq39Nh+0HpQp1Mvr5hidURd3UBgv"
        "I4VUBTqW8Un/Q8L7pA6kF3B8h4uQxYuGLr1PzWZfQFnSNbMANNy5Wl/qKfSqdS9HKZXHzKF2uy36"
        "TvuWyW2156pEVBpKEtlKoRXPU1E38EaSH/2QaRyjnIZAijCLpEotdz2lefBxGYk11HLnkld2oq3i"
        "xmRo6tFY26nE4J4B3Xlr2+WFrg75PEkMa24SHoADkhegKTqCOMjPeNRMAwEH9h5RJG+IQVZwON2G"
        "wVwOm3xzAcd71CgDj83fm8Ikk72F8FrSl7lWQ33Ex4iXmJhL9X+c+7MuROMTUtH+DDydinownrNl"
        "twVYwEq1ZUjbXkCAIHsIgas24rIsQh2qRJt7WcDz+VqEOSADwTb8oliQ58XKlI21ehk6pp7mbDlw"
        "DWBvhDFrlWJDFa6MGN+ltOjsxJK0ks5YNs/MdJiopEgX94pIC80K3V783ldt//kGo2w2bi7vqF+e"
        "LdU0fEOSrfrHXZCHVKJGUk8jyEKeFQOetPtTisJoCSSCDzP2Q6kYF2054ubCWZZWAS7A46DjfaCa"
        "Bs3pU02MxjrItx2bAb7XoT2kkPk5/ZlV0RKp/vggCEzAT62X2vNR+Nb2jqTELejCJRUznX1Pqv47"
        "PqW5NHNB9FEmjac7ji5Ml82H58WzG6payQunTrQjXkoaZ6VUxD9OzdRbk+fvRb9duEkRjfl0zpcF"
        "lrb1jqBKtsl13TjdB+vi7Fh5HYIq8vZ/b5zKpJ0ehoR2iMPdqvBi9SG7X7nJymL1hJzzos+CrMne"
        "FeYQizdnMho9lR59dInmRBH1bKkfoGkTOiRJBid9PwxgCW0VFFgy96aF5XrVFGJUTc1pDBAPDQuy"
        "8uOPt9uIn0WvnV+6G9DdegIWwR6fwB9OlblsE0NQPPGJRsfqFN/nfQvte+/YwO6q0T/pqLBC9ePU"
        "7eADp+GKQuJABTklaJrwgc1sSXRnoRG2V6/ueshg4yFlz7uNK/U6QT3KertaOGcWY27unhoNyZf3"
        "0amFJZZ7XPeJgHfMcNEQgG91+HIq3eVKheNuNK2qZldlFr3iwPIn+hoYJyqcOqLsODgvXGVwxeC5"
        "cvlXDy8GHPoMNjvnAdfHVoVWLIpehyDTbHIZWHUjp5M8ISZDmaWDwAmsJGfdHo1OH83xBXqeFTPd"
        "tRSy6YBv9nNiLj7LeYoC5QnY6XGuIcLAO4rjLRy0sfxFak5wlB8LGrPpBzTVX0BoPGbKn6SWen0J"
        "ZGf9dA3BfWFOq3Av4jV8Y11rkERsiy5wJbgRX5ypwJtVBU2MchZ9H0YeU/zO5IH0uObd/X7LFLZR"
        "OxEFH397gOnku22GgIQVpAClKKawvM8CZseVcoth+Da0lh2L9t3bduCLuCwW6TMBUmGedBD/9ef3"
        "cxhf2NJASv8Ly+D1onLpuPkXVIkdliJW142JfZTdoN9ThKLnkoQvXVcI6usU65OX8BnpNnCzvGx1"
        "10vU/fzuVF8Q7KGu6Zaetp76J9EPTUNte9yEg8Y2E61szLohP+I33OgYsjsoi8fJj9OKOjcvUhNa"
        "QfbgSEWxMdHqwZtMiNovxsPi39ed/fK3z0V6ftILIt7UOR//yMGMKvRurJYPX6YreZXWBQUpgcyY"
        "wUcdeTYZV0D68JD5+0c/mTEgLxXVdl+SNG6GlgWkK8b4GedRfIL6cy9N26HfWYFcYxm+JBTlEtUZ"
        "pCvELapFjVE4Fv2/EvKh2loDsuyA5U9f7SHoUc4XUfoLGqn50qzLcNu7xngnO4uD2xUIbyBOsCLz"
        "GLUhwkgJ6F7LCcemOrLQU/sQBDo2zgfKGcnYLN8r4UoYgpLJEiN7+RzRxQKKTB/ULefotF1o9Y2V"
        "CzHkgCZhtRMruGg5gW7CLmpto52M2yeHJBDslV5kvFMmenFx1QOm7+Fd5RUn6rfoj9fImPjra1Vc"
        "fnp2fzTdr5dxcSekqQuZZM0abp0h4MeJhNggerYUUYov5UcLvwjooYTMpXjvcGQ0OjSvrYH6f/Dm"
        "CtjhM0Li0lU947uP09DfKNAabLQvqhDxnnMNjFtgZgRA1H3wfiL+zfl41m/PQxdVWa+rv/qZsOr5"
        "GkRxqawmoxCEru/aCGDWPlJYorFjx0M0NzmqNmb3jYkAsZd6kVd9lYkeXSjCdt/QTvjaOQ8cxOh0"
        "+yerNEGkBdiY2KZihedOmmn4l9CJ4npWTLi08U7DG/IvT46e7PlnvCw1GEsvxjMvb8Icss8x457A"
        "6uhUn9bb7L8rHWJHaOPmAaUHYcS8WPoMQuy0XxRD42ArEnyfds/mvSHZHQu7/pheOotUv4e5XH5z"
        "5Bi8ASYtWPtagl6yfXOgUUFMZ8p+12Z/xpoTHddn7DWSgY4+B26bU7qLDstKGKpUqBUlusUQFNXh"
        "FnSPksvu2eP+2Qr7+4XInE4U1PlUvPR/YrS47ZbhQHKlGQx1aMRQktIQV2aJxCoixJ5Hye2Bu3Bu"
        "mijW3KMu04Dhh7kkhaqisYtQxJIaPskXLsP7sxB3t284UnDz7wUcbjd7/OZdy8BkfRdoX4qizcFr"
        "E7s6/AEviaqyVg48GgjMl4WfmueK8XlLhNhgrA3qJP2j7+97m/0GG0bJ7B79At/XUKo5OSzmVQ5a"
        "b5AfBTsp2jDZMNlmCz0tp0GL/1wuOqooLC2goC4FWSXu2aPfM+LJCD6hKVkWJKq5xxgKOrrQJvKD"
        "yYsSARtgP2LQ8TnlqrEORJDKzJhpRYAdtrpb/vzAQMDNtTccMqUzpjStxy6gug6ABSUNWqDgGb2F"
        "A8AEmiQb0ZQ8f+Un/RZWewQE/EFBfyDauxRZzxUcKL/xgak1/8Env1Qj2ETYWJ/vPcmZkdnKIx0a"
        "OoMFc8ypJaVLOn9FsQhZgvRzKIs0xjxcmRpaIbQ1XrqEU3dz41HCMvgZ6RDv9wYE/DinPsLHr5aU"
        "TgfuN+8iR0ocSpLrzmxTrHm6GhKjTUERJCrF1o/8K9BM8XiKhmyctYpErNobdN6CpFrEy6HNAiBK"
        "SLhBGB7ZM1jZRFJnojvlMk+kmgbqCRmADiyPldLxb+FoZgj9QvMbZL5KKeP1oetYzk6t2ApiKVIX"
        "GE7+hTyvnGlFiprb94dP0Wb96G7c6sNgeDUYKBupPBLBM1+XBQOWJ2/xzM1AG7mjQB8Kb9/kZgIP"
        "JazQAAUSK3H1CTJ10HVsAazEf8knsEPa36lsme00Ul3LfPtn5P7LEsVrIugAF0kNqpPq8a2dLkyQ"
        "rEPQ7qhQt0R7D1DfVBPV9UPYdLbn5DQU5EQd6zh/H8A0YX4kSVx1W4i3EqkaAih3d58L/NOkBXMx"
        "LaMKzS+dWCBAvgn0Vz3UaWuqrur7MswjpAA0VKM+D/6gp2VrZq7TS9gpv4rAvxV5PUtMDppXZP7R"
        "GgK+DKSxS7518evIiXn/0LpMAtEe39E4z+rD4kBI3VO179TZzIy0QYksLJEQB5AlQvIqQBBBPc/0"
        "CIHgDsQgBZc33lZ3j1tvUxVAxNdSxiuFbN0SLt4i7VBNpiRJ9E6rjwLQkmsOLoKY46gayiF/rn92"
        "mA2PCZGiw90Doz34ByTzsE4muBBxstdJnBIH6ZlyYpMwg4+Wpck82FU32pCGCZ3PVDKuMAIK5Esn"
        "a3d5BxFQxSa33TqNPzojDDmf2TUjHSrc0ApiZO9yr4pcEmRFhnflOIHdGePwskbiBMsO6IMnKA1Z"
        "twSPlhBpl7dJrh1t8a+Q6k02JShHREijZIDLNehJPU7Hpaoqk5T50paVY/mBeviBwHpXo3fgrRe+"
        "5NZXCrXjcupLStYAoOULuxg+R7QYEX0ThHTvIFXdow6XlehvsbbZUGy5k3DUW6aoMyPK3u6oaUHn"
        "geG6dcpNsT34L9nt1vcWfU55JbSiXVQeIxtHZovtjHkVNicXC5s4L2aNT5PFK8OPIM5iUjsR8pgb"
        "TCrdwRsC18FMQ3vXo+evZY2JBV82jeCgx6jp0NnPLb5qP5Ocbbpnor7cdKPzX2mvnnFxF53pb/Tn"
        "vraayALUSbwdu/pXaYHJCkwtfKUQb7mR/r1A1NCJI5EKldqKEvtS+n4pu3vg++jcl1DxeotiFIYc"
        "X64b3EGFhNUdOZitDKg4UPwtqdkakckSq1bL18PBwZlS13UtVHWUvn80fkzvnKYXsdy3falRlIqB"
        "jgdsu0gCZL0oXhECHEMjx0DjbGlXDTFQxQwIk8ptWWv3iyZCER615Va9z8XTaUHdApUmBqhcY7TJ"
        "rHGrgVXbr/zl7zZ2xIkXE/tATzZAR7qJSRRH0QZmzuILXkVBA1EfTzDpoB16N3HAwZdQ4mQaTqR8"
        "vnK2xfKZaHyEEUwZErf6DnXJgPz5wLHW40DmGZqvffO2uyXd3RGs6ASqLqz0p3xymgROqD8RbDyS"
        "DhmS9FhPi2YsrdR8WO/tYeiQCx8fwqP7GG9E3StPYWeJIk2xdGZw8VHnOvPvbMkMoKejrZ3Rw2Wy"
        "LupZlY2S9GWUoJYJC2tn2WmbiUlSEEyXIRk/SlNALpl7S6ZiGrsyvmLrGH2KEkd2ckuMhGcAguKT"
        "3Smc6qo5FjrjQt5EzrFMtN2gdM6fIccY9KlMRTO7OfpFGvVBECC942hwJfmjL3pfMeyDelS4JtpJ"
        "mEKgWGb5NpAYSDHNbWzx6xU6dZP2c2hakjU6UbyLa1/xQezDyfgh9vhY6PHiKm5cbV9wRTfursHr"
        "MFFo3UIbTDV+QWj1rd8QjFyv9BlSYxKS6tvNWdRxUlFYgnJanMoiX33NeVfev3rb7BvUp4fWb4Tu"
        "zebnn/XcpFbaiiZxpMUobc7IhiHTvqsevqQX13WrP4B7kVlGwd0GSwW8DRGnwFs921ZkIXdoP3tv"
        "wvwV6XaH5gMwNdAn7o9nwsH7ast7kJU1Xp+OkfVaMH/1RQOca0RXYgCGmoyxyXKrw01c9X5bY567"
        "ng+JJNLTj11L1y9+PNftV/W6BXoHLdp5pwaGjMg1CzovR+MEofNAkMjqOoxbxllPsZiio81UhQCf"
        "FQV+7MUXyP44oHb0JKbjYCrDCYkLfC5+MeOUHyr0XdKxivIVtbYSh7ho7ONc7OJaahsFJ3cqbzm3"
        "BOc82QJaQ+xeOcQSzpYZtUiGfDonP6XKCRhZ+UFCYEO/FVDs/JWFTTgnQqdpJzFFmUFPlzir+TXy"
        "u34mZwUavOdwdr4AoINtNACxesFUZylnXPFbuLri5aoGuD5wEi1Y4uQsD1OS3oref1mHyAJC0mH9"
        "GogH/NhF4Mxc9ZTiIUW/YOZSuy+FypA/nwxJn96uKK3vEe9d59f14Un+cA39q/jJ/111uAruZ2YJ"
        "6GRGOTzrXt2hXPnGptaz45H1CjPswSKXpo1F4pPUQW4l73qv2pbjl1Q66vb62I4qr3s4YLA825K9"
        "F27ZHQRqeUc4CXwIawcVE6V6mVHUtnP03l4AyE7FpuZB5k4L9lb70rCIq8zRupN9P6VtjA/3UZtn"
        "SChsG9hvz3B5PFeY8D9Bw94IjCUAd5I7DXelF21TwHqgcfyK0DpCuEj2BPsxfEbl1w3lppvGCEzQ"
        "9qwdmOZKrcybJ7IBZrvEJUIGLtwfYe4QmJpYwftlPClX/ZBD5k/wGpD2V5RexvvZczeJicUO+qrv"
        "3IixasrlbJKgk2rchWG0SUXR+hBj9B5LIvyB8mfU7XH7lDoWDrad3ERpvEF7rVHoooA45FLe7OIR"
        "qIzP223yR3JtO6SXZjeHlb+h5BuN0UCRAIZgmfGmRjRbn8GHuEMT9AuuQe46UdUGlviw1sMBXsF5"
        "C6KvGUw2Ca1xte76WWA0Af5gCAz/QXI5XOUkl9YdRivibrcpK2cjun23qq/FR233+0ZOwYtERylk"
        "fMfjN1ltwyhqM0uG0OaCkFOptEWu45EN5YpfhwQ/keJlqd2GaejeoUZ6WzMQaiky0pxVzQkpLsig"
        "Y+kMrrUtbWlGN671P3pwWvU+33LJ6AxmpOmwb24A5Ovli/cvZv2O8ahh4P5vJWm9GhZ8jIvMHSdG"
        "o45AnCrlKygGx5ypUBed7GuODxYGKiVnzcgd1ZbrpaQG1dwmTUeUkgTSLPH8ThVNq3YChaZ9Loln"
        "IrCFerdv/kpIbAV+meeCkuxiyIgwQiFWvjjZbLmSimVbXTBXkIom20QIyB7bvtLXeG3ieR7MJhd3"
        "zlDoeOGpVLXdypxFOkS1fMVNgyjGdhbmWG1DN/xJNmn3XJtnA8VueJnt3iRLfaE6I/X0d9hXAAJW"
        "wlIoC8BxEnQcegTdLOlHUYw9OKXJc/irt4Rb9VqnlafTnN1J4xnb/kmbcodEFarLALte9CM97FMg"
        "4dPJpuYbgqFeXeS5WEVmpBBC8mmH9Bu1yCbeTTchaoC9/C/eGpTn5oYNB13Nx11L6VXHh1IfaT7h"
        "xqkrHPPwGUCMgwoCL+5J1TjCaIRguT06jCFRfYhImNKl082g12eAdgSLkowxUIv+hdr1evqdJaUo"
        "9nkodw518npNZl9L9PlTHj613FuIu2sg79qL96bhjD/NrZXcciqCj85aHnWgPf6ltUSpb06yOgJG"
        "xlHGoth2/f9LDRLfiBysqQpdApyKyrj1bUg6ipg2M2IhLAVn7j5Q5YuvD7zzpU+IMT6ecr9jmYUE"
        "VwKrU9GhsGPXnbWKC2kBEvut5CsjYhmDZ6XU6RqgPvIzFL7hdNYcTDkwsOXb4aPOiNMNVfUd6CE6"
        "2lHGadzZ2t3z9YBN4X6DEF3y0qWznz71JJzHUA=="};
static const Fixture kFixture8 = {
    "big", "o=16:mem=64k", 16u, 65536u, 201024ull,
        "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"
        "WkOAukh8fx9cQHh7tAA="};
static const Fixture kFixture9 = {
    "rep", "o=32:mem=256k", 32u, 131072u, 5520ull,
        "AGf7g31wJFwoGz/T1ErJw7D1ECYI9AZPa9SEhJ+X6lcFiMnQXfZN8y595cCdwD+WNwy/9osAAAAA"
        "AAAAAAAAAAAAAAAAAAAAAA=="};
static const Fixture* const kFixtures[] = {
    &kFixture0,
    &kFixture1,
    &kFixture2,
    &kFixture3,
    &kFixture4,
    &kFixture5,
    &kFixture6,
    &kFixture7,
    &kFixture8,
    &kFixture9,
};

static bool DecodeB64(const char* s, std::vector<unsigned char>& out) {
    out.clear();
    int val = 0, bits = -8;
    for (; *s; ++s) {
        char c = *s;
        int d;
        if (c >= 'A' && c <= 'Z') d = c - 'A';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
        else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '+') d = 62;
        else if (c == '/') d = 63;
        else if (c == '=') break;
        else return false;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 0) {
            out.push_back((unsigned char)((val >> bits) & 0xff));
            bits -= 8;
        }
    }
    return true;
}
}  // namespace Ppmd482Fixtures

static void V482PpmdSelfTest() {
    using namespace Ppmd482Fixtures;
    STAdd(L"7z PPMd decoder (4.82.0 slice 1) -- NOT IMPLEMENTED, "
          L"non-empty streams refused");
    for (const Fixture* f : kFixtures) {
        std::vector<unsigned char> stream;
        bool b64ok = DecodeB64(f->streamB64, stream);
        std::vector<unsigned char> props = {
            (unsigned char)f->order,
            (unsigned char)(f->mem & 0xff),
            (unsigned char)((f->mem >> 8) & 0xff),
            (unsigned char)((f->mem >> 16) & 0xff),
            (unsigned char)((f->mem >> 24) & 0xff)};
        std::vector<unsigned char> out = {0xaa, 0xbb, 0xcc};
        bool ok = Ppmd482Decode(props, stream.data(), stream.size(), out,
                                f->size);
        std::wstring name(f->name, f->name + std::string(f->name).size());
        std::wstring spec(f->spec, f->spec + std::string(f->spec).size());
        if (f->size == 0) {
            STCheck(b64ok && ok && out.empty(),
                    L"ppmd fixture " + name + L" " + spec,
                    L"empty output succeeds");
        } else {
            // Acceptance bar for a future slice: this must become a
            // byte-exact decode.  Today it must refuse and clear `out`.
            STCheck(b64ok && !ok && out.empty(),
                    L"ppmd fixture " + name + L" " + spec,
                    L"refused (not byte-exact yet), out cleared");
        }
    }
    // Corrupt / truncated / invalid-props inputs must return false.
    {
        std::vector<unsigned char> stream;
        DecodeB64(kFixture2.streamB64, stream);  // rep fixture
        std::vector<unsigned char> props = {
            (unsigned char)kFixture2.order,
            (unsigned char)(kFixture2.mem & 0xff),
            (unsigned char)((kFixture2.mem >> 8) & 0xff),
            (unsigned char)((kFixture2.mem >> 16) & 0xff),
            (unsigned char)((kFixture2.mem >> 24) & 0xff)};
        std::vector<unsigned char> out = {1, 2, 3};
        bool trunc = Ppmd482Decode(props, stream.data(), stream.size() / 2,
                                   out, kFixture2.size);
        STCheck(!trunc && out.empty(), L"ppmd truncated stream",
                L"returns false, out cleared");
        std::vector<unsigned char> flipped = stream;
        if (!flipped.empty()) flipped[0] ^= 0xff;
        out = {1, 2, 3};
        bool flip = Ppmd482Decode(props, flipped.data(), flipped.size(), out,
                                  kFixture2.size);
        STCheck(!flip && out.empty(), L"ppmd flipped first byte",
                L"returns false, out cleared");
        out = {1, 2, 3};
        bool badProps = Ppmd482Decode(std::vector<unsigned char>{4, 0, 0},
                                      stream.data(), stream.size(), out,
                                      kFixture2.size);
        STCheck(!badProps && out.empty(), L"ppmd short props",
                L"returns false, out cleared");
        out = {1, 2, 3};
        bool badOrder = Ppmd482Decode(
            std::vector<unsigned char>{1, 0, 0, 1, 0}, stream.data(),
            stream.size(), out, kFixture2.size);
        STCheck(!badOrder && out.empty(), L"ppmd order 1 props",
                L"returns false, out cleared");
        out = {1, 2, 3};
        bool nullIn = Ppmd482Decode(props, nullptr, 0, out, kFixture2.size);
        STCheck(!nullIn && out.empty(), L"ppmd null input, non-empty output",
                L"returns false, out cleared");
    }
}
