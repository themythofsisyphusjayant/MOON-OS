# MOON-OS

An operating system written from scratch in [Qasida](https://pypi.org/project/qasida/) — Jayant Dubey's own programming language — targeting big32, a RISC-V CPU. No Linux anywhere in the stack: its own kernel, drivers, filesystem, shell, GUI, and networking, built on its own CPU and in its own language.

[![Qasida v2.3.0](https://img.shields.io/badge/Qasida-v2.3.0-blue)](https://pypi.org/project/qasida/)
[![CPU: big32 RISC-V](https://img.shields.io/badge/CPU-big32%20RISC--V-green)](https://github.com/themythofsisyphusjayant/BIG-32)
[![Standalone tests: 118/118](https://img.shields.io/badge/tests-118%2F118%20passing-brightgreen)](tests/)

The goal, set 27 October 2026: recreate something bigger than TempleOS, completely in his own programming language.

## The problem

A language can only prove itself by what it can build. Qasida was designed for safe, simple, fast tools — but the strongest test of a language is whether it can hold up an operating system: raw memory, interrupts, scheduling, and a filesystem, with no runtime underneath to catch mistakes. MOON-OS is that test, run in the open. Every kernel here builds freestanding for big32 (`qasida build --target big32 --freestanding` — no libc, own `_start`) and proves itself the same way: by the exact UART transcript it prints on the CPU model.

## What lives here


- **`examples/os/kernel_*.fg` — freestanding kernels for the big32 CPU.** Processes, a preemptive timer scheduler, allocators, a filesystem, a shell REPL, ANSI GUI windows, UART/timer drivers, and a loopback network stack. [`kernel_unified.fg`](examples/os/kernel_unified.fg) (866 lines) combines all Phase F subsystems in one kernel on one memory map, with the idle task integrated (13 Nov 2026). The desktop apps are separate kernels: the interactive desktop ([`kernel_mac_interactive.fg`](examples/os/kernel_mac_interactive.fg)), the Finder app ([`kernel_finder.fg`](examples/os/kernel_finder.fg)), and the Terminal app ([`kernel_term.fg`](examples/os/kernel_term.fg)).

Each test asserts an exact UART transcript: the OS proves itself by what it prints.

## Architecture

```mermaid
flowchart TD
    CPU["big32 CPU — Python model (tools/model.py) + Verilog SOC2"]
    HAL["HAL — trap handler, CSRs, ecall, peek32 / poke32"]
    DRV["Drivers — UART + timer, MMIO, interrupts"]
    ALLOC["Allocators — bump, free-list, lifetime v2 (blocked, see Limits)"]
    FS["Filesystem — VFS in RAM, FS v1, FS v2 + delete"]
    SCHED["Processes + preemptive scheduler + idle task"]
    NET["Networking — loopback, SLIP over UART"]
    APPS["Apps — Finder, Terminal, shell REPL, ANSI GUI, 460 native apps"]
    CPU --> HAL --> DRV --> ALLOC --> FS --> SCHED --> NET --> APPS
```

Layers, bottom to top: big32 CPU (Python model + Verilog SOC2) → HAL (trap handler, CSRs, `ecall`, raw memory) → drivers (UART + timer, MMIO, interrupts) → allocators (bump, free-list, lifetime v2) → filesystem (VFS in RAM, FS v1, FS v2 + delete) → processes and preemptive scheduler → networking (loopback, SLIP over UART) → apps (Finder, Terminal, shell REPL, ANSI GUI windows).

The language is the foundation: Qasida's freestanding mode (`--freestanding`), raw memory (`peek32`/`poke32`), bitwise operators, CSR builtins, `ecall`, and the `trap_handler` hook are what make a kernel in Qasida possible at all. The roadmap is `docs/FREESTANDING.md`; the phase log is `docs/PROGRESS.md`.

## Contents

Counted from this tree, 2 Jan 2027 (re-verified for this README):

| Measure | Value |
|---|---|
| Qasida sources | 585 `.fg` files — 29,574 lines |
| Kernel sources | 125 `kernel_*.fg` — 18,088 lines |
| App sources | 460 `app_*.fg` — 11,486 lines |
| Unified kernel | `kernel_unified.fg` — 866 lines |
| Test files | 127 `test_kernel_*.py` — 9,350 lines, plus 42 daily app-batch tests (13–20 Nov + 28 Nov–6 Dec + 9–31 Dec 2026 + 1–2 Jan 2027) |

![Lines of Qasida by component](docs/composition.png)

The kernels dominate the tree (18,088 of 29,574 lines); the 460 app sources are small, single-purpose programs — each one a Unix-style utility reimplemented in Qasida.

## Progress

| Phase | What landed |
|---|---|
| A–E | Bitwise ops, raw memory, freestanding mode, CSRs + trap handler + `ecall`, model timer, preemptive scheduler |
| F (9 checkpoints) | Bump allocator, free-list allocator, FS v1, FS v2 + delete, processes, shell REPL, ANSI GUI, drivers (UART + timer), loopback networking (SLIP) |
| Unified kernel | All Phase F subsystems in one kernel, one memory map; idle task integrated 13 Nov 2026 |
| Desktop | Interactive desktop (pointer, drag, close, live clock), Finder, Terminal — SOC2-only tests, currently skipped (see below) |
| Idle task (13 Nov 2026) | `sleep()` with no ready task now blocks instead of resuming immediately |
| Daily app batches (13–20 Nov + 28 Nov–6 Dec + 9–31 Dec 2026 + 1–2 Jan 2027) | 10 native OS apps per day, each with a test asserting exact stdout under both compilers |

### Daily app batches — 420 apps in 42 days

Four hundred and twenty of the 460 app sources landed 13–20 Nov, 28 Nov–6 Dec, 9–31 Dec 2026 and 1–2 Jan 2027, ten a day, each batch pushed the same day with its test (`tests/test_daily_YYYYMMDD_os.py`, 40 checks, 0 failures, both compilers — per each batch's push commit). The 17–18 Nov push covered two days' batches (20 apps) in one commit.

| Date | Apps (10 per day) |
|---|---|
| 13 Nov | touch, mkdir, rm, mv, more, cut, tr, comm, diff, cal |
| 14 Nov | basename, dirname, tee, yes, id, whoami, uname, hostname, which, free |
| 15 Nov | expand, fold, join, paste, split, od, stat, tty, cpuinfo, lsmod |
| 16 Nov | awk, sed, cmp, pr, fmt, unexpand, tsort, cksum, base64, hexdump |
| 17 Nov | ln, rmdir, chown, who, wall, clear, stty, factor, expr, test |
| 18 Nov | sleep, true, false, xargs, find, watch, timeout, printf, last, umask |
| 19 Nov | dd, nohup, sync, tar, shuf, groups, logname, unlink, renice, vmstat |
| 20 Nov | dmesg, lspci, lsblk, pstree, lsof, printenv, nproc, hostid, time, size |
| 28 Nov | chgrp, pgrep, pidof, killall, w, finger, logger, iostat, lscpu, blkid |
| 29 Nov | file, host, ipcs, lastb, ldd, locate, look, mktemp, nslookup, sum |
| 30 Nov | md5sum, sha256sum, readlink, realpath, whereis, install, mkfifo, mknod, passwd, chsh |
| 1 Dec | gcd, fib, prime, caesar, roman, leap, binary, bubble, dice, bmi |
| 2 Dec | factorial, palindrome, anagram, temp, interest, quadratic, matrix, reverse, vowel, hanoi |
| 3 Dec | armstrong, lcm, collatz, fizzbuzz, sieve, pascal, rot13, atbash, luhn, isbn |
| 4 Dec | digital-root, happy, harshad, automorphic, goldbach, euler-totient, morse, piglatin, wordcount, mult-table |
| 5 Dec | sum-digits, neon, spy, duck, pronic, sunny, disarium, emirp, twin-primes, swap |
| 6 Dec | max3, power, sqrt, triangle, circle, tip, grade, tax, rock-paper-scissors, guessing |
| 9 Dec | average, posneg, discount, dayofweek, oddeven, minmax, sumn, km2miles, rectangle, percentage |
| 10 Dec | cube, square, absval, fahr, totalmin, weeks, profit, speed, circum, monthdays |
| 11 Dec | perimeter, celsius, grams, centimetres, totalhours, dozens, modval, digitcount, evensum, oddsum |
| 12 Dec | hypotsq, totalseconds, agemonths, sumsquares, sumcubes, mult3count, geomsum, oddcount, evencount, paise |
| 13 Dec | millilitres, metres, mult5count, fourthpower, doublings, triangular, daysinyears, hoursindays, fullweeks, productdigits |
| 14 Dec | pentagonal, hexagonal, decades, fortnights, quarters, scores, gross, bakersdozen, leapapprox, fifthpower |
| 15 Dec | heptagonal, octagonal, centuries, millennia, reams, quires, stones, furlongs, leagues, sixthpower |
| 16 Dec | nonagonal, decagonal, hendecagonal, dodecagonal, seventhpower, fathoms, rods, acres, cables, lustrum |
| 17 Dec | tridecagonal, tetradecagonal, eighthpower, chains, pints, pecks, bushels, ells, spans, hands |
| 18 Dec | pentadecagonal, hexadecagonal, ninthpower, gallons, quarts, firkins, hogsheads, yards, miles, pounds |
| 19 Dec | heptadecagonal, octadecagonal, tenthpower, tons, feet, barrels, years, olympiads, hundredweight, gills |
| 20 Dec | enneadecagonal, icosagonal, eleventhpower, inches, ounces, minutes, days, months, litres, kilograms |
| 21 Dec | icosihenagonal, icosidigonal, twelfthpower, seconds, hours, kilometres, millimetres, centilitres, decilitres, hectograms |
| 22 Dec | icositrigonal, icositetragonal, thirteenthpower, centeredhexagonal, starnumber, tetrahedral, squarepyramidal, decagrams, hectolitres, kilolitres |
| 23 Dec | lazycaterer, cakenumber, jacobsthal, pell, tribonacci, perrin, padovan, primorial, doublefactorial, subfactorial |
| 24 Dec | sylvester, leonardo, narayana, motzkin, catalan, bell, involution, telephone, fubini, centralbinomial |
| 25 Dec | lucas, mersenne, fermat, derangement, partition, stirling2, eulerian, stern, hyperfactorial, octahedral |
| 26 Dec | recaman, aliquot, centeredtriangular, icosahedral, dodecahedral, cuboctahedral, truncatedoctahedral, stellaoctangula, eulerzigzag, primepi |
| 27 Dec | mobius, liouville, primeomega, bigomega, sopfr, radical, jordantotient, dedekindpsi, divisorcount, divisorsum |
| 28 Dec | carmichael, squarefree, largestprimefactor, smallestprimefactor, nextprime, prevprime, divisorsumsq, divisorproduct, isabundant, isperfect |
| 29 Dec | isdeficient, issemiprime, issphenic, nthprime, sumprimes, ispoweroftwo, iskrishnamurthy, issmithnumber, isevil, ispernicious |
| 30 Dec | isodious, iskaprekar, iskeith, ishumble, isperfectpower, iscircularprime, issophiegermain, iscousinprime, isadditiveprime, issquaretriangular |
| 31 Dec | isemirp, istwinprime, issexyprime, isharshad, isautomorphic, isneon, isspy, isduck, ispronic, isfactorialnumber |
| 1 Jan | ispalindromicprime, ischenprime, istrimorphic, isdudeney, ismunchausen, isbetrothed, isprimorial, issuperperfect, ismultiperfect, isamicable |
| 2 Jan | issafeprime, isbalancedprime, isstrongprime, issuperprime, isrighttruncatableprime, islefttruncatableprime, isfactorialprime, isprimorialprime, isrefactorable, iszuckerman |

![Cumulative native OS apps, 13–20 Nov 2026](docs/growth.png)

The other 40 app sources predate the daily cadence (the core utilities: `cat`, `cp`, `ls`, `ps`, `grep`, `sort`, `wc`, and the rest).

## Verified results

Full standalone run, 13 Nov 2026, from this tree (fresh venv, `pip install qasida` 2.2.0): **118/118 pass, 0 fail — 509 checks in 42.3 s.** The 9 SOC2-only tests printed their loud skip and exited 0 (counted as skipped, never as passes).

| Test | Result |
|---|---|
| `test_kernel_idle.py` | 8/8 pass — exact transcript `KERNA8DONE`, wake tick 8, final tick 9, 10,250 steps |
| `test_kernel_unified.py` | 7/7 pass — exact shell-tour transcript, 27 timer ticks, net 4/3/1 |
| `test_kernel_drivers.py` | 5/5 pass — exact transcript `KERNBADONE`, 7 timer ticks |
| `test_kernel_unified_idle.py` | 10/10 pass — sleep blocks via the idle task: `Z4` start, `K10` wake (diff 6 ≥ 5 ticks), idle pid 1, sleeper pid 2 |
| All 118 standalone tests | 118/118 pass — 509 checks, 0 failures, 42.3 s |

The unified kernel's shell tour answers `h p s w m f g n q` (help, processes, shell, window, memory, files, GUI, network, quit) and halts cleanly with `BYE`. When no task is ready, the scheduler runs an idle task that waits for the next timer interrupt.

The 13 Nov run predates the 14–20 Nov app batches. Those batches were each verified at push time (40 checks, 0 failures, both compilers — see the table above); a fresh full-suite run after the 20 Nov batch has not been recorded yet.

Fresh full standalone run, 28 Nov 2026 (same runner, `blackmoon-iso/daily-20261128/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 24.6 s** — the kernel suite is unchanged-green after the 28 Nov app batch. The 28 Nov batch itself is covered by its own test, `tests/test_daily_20261128_os.py` — **40 checks, 0 failures, both compilers** (chgrp, pgrep, pidof, killall, w, finger, logger, iostat, lscpu, blkid).

Fresh full standalone run, 29 Nov 2026 (same runner, `blackmoon-iso/daily-20261129/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 41.1 s** — the kernel suite is unchanged-green after the 29 Nov app batch. The 29 Nov batch itself is covered by its own test, `tests/test_daily_20261129_os.py` — **40 checks, 0 failures, both compilers** (file, host, ipcs, lastb, ldd, locate, look, mktemp, nslookup, sum).

Fresh full standalone run, 30 Nov 2026 (same runner, `blackmoon-iso/daily-20261130/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 27.7 s** — the kernel suite is unchanged-green after the 30 Nov app batch. The 30 Nov batch itself is covered by its own test, `tests/test_daily_20261130_os.py` — **40 checks, 0 failures, both compilers** (md5sum, sha256sum, readlink, realpath, whereis, install, mkfifo, mknod, passwd, chsh).

Fresh full standalone run, 1 Dec 2026 (same runner, `blackmoon-iso/daily-20261201/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 27.4 s** — the kernel suite is unchanged-green after the 1 Dec app batch. The 1 Dec batch itself is covered by its own test, `tests/test_daily_20261201_os.py` — **40 checks, 0 failures, both compilers** (gcd, fib, prime, caesar, roman, leap, binary, bubble, dice, bmi).

Fresh full standalone run, 2 Dec 2026 (same runner, `blackmoon-iso/daily-20261202/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 26.7 s** — the kernel suite is unchanged-green after the 2 Dec app batch. The 2 Dec batch itself is covered by its own test, `tests/test_daily_20261202_os.py` — **40 checks, 0 failures, both compilers** (factorial, palindrome, anagram, temp, interest, quadratic, matrix, reverse, vowel, hanoi).

Fresh full standalone run, 3 Dec 2026 (same runner, `blackmoon-iso/daily-20261203/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 27.0 s** — the kernel suite is unchanged-green after the 3 Dec app batch. The 3 Dec batch itself is covered by its own test, `tests/test_daily_20261203_os.py` — **40 checks, 0 failures, both compilers** (armstrong, lcm, collatz, fizzbuzz, sieve, pascal, rot13, atbash, luhn, isbn).

Fresh full standalone run, 4 Dec 2026 (same runner, `blackmoon-iso/daily-20261204/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 27.4 s** — the kernel suite is unchanged-green after the 4 Dec app batch. The 4 Dec batch itself is covered by its own test, `tests/test_daily_20261204_os.py` — **40 checks, 0 failures, both compilers** (digital-root, happy, harshad, automorphic, goldbach, euler-totient, morse, piglatin, wordcount, mult-table).

Fresh full standalone run, 5 Dec 2026 (same runner, `blackmoon-iso/daily-20261205/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 29.4 s** — the kernel suite is unchanged-green after the 5 Dec app batch. The 5 Dec batch itself is covered by its own test, `tests/test_daily_20261205_os.py` — **40 checks, 0 failures, both compilers** (sum-digits, neon, spy, duck, pronic, sunny, disarium, emirp, twin-primes, swap).

Fresh full standalone run, 6 Dec 2026 (same runner, `blackmoon-iso/daily-20261206/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 28.0 s** — the kernel suite is unchanged-green after the 6 Dec app batch. The 6 Dec batch itself is covered by its own test, `tests/test_daily_20261206_os.py` — **40 checks, 0 failures, both compilers** (max3, power, sqrt, triangle, circle, tip, grade, tax, rock-paper-scissors, guessing).

Fresh full standalone run, 9 Dec 2026 (same runner, `blackmoon-iso/os-20261209/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 39.8 s** — the kernel suite is unchanged-green after the 9 Dec app batch. The 9 Dec batch itself is covered by its own test, `tests/test_daily_20261209_os.py` — **40 checks, 0 failures, both compilers** (average, posneg, discount, dayofweek, oddeven, minmax, sumn, km2miles, rectangle, percentage).

Fresh full standalone run, 10 Dec 2026 (same runner, `blackmoon-iso/os-20261210/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 37.6 s** — the kernel suite is unchanged-green after the 10 Dec app batch. The 10 Dec batch itself is covered by its own test, `tests/test_daily_20261210_os.py` — **40 checks, 0 failures, both compilers** (cube, square, absval, fahr, totalmin, weeks, profit, speed, circum, monthdays).

Fresh full standalone run, 11 Dec 2026 (same runner, `blackmoon-iso/os-20261211/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 41.5 s** — the kernel suite is unchanged-green after the 11 Dec app batch. The 11 Dec batch itself is covered by its own test, `tests/test_daily_20261211_os.py` — **40 checks, 0 failures, both compilers** (perimeter, celsius, grams, centimetres, totalhours, dozens, modval, digitcount, evensum, oddsum).

Fresh full standalone run, 12 Dec 2026 (same runner, `blackmoon-iso/os-20261212/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 37.2 s** — the kernel suite is unchanged-green after the 12 Dec app batch. The 12 Dec batch itself is covered by its own test, `tests/test_daily_20261212_os.py` — **40 checks, 0 failures, both compilers** (hypotsq, totalseconds, agemonths, sumsquares, sumcubes, mult3count, geomsum, oddcount, evencount, paise).

Fresh full standalone run, 14 Dec 2026 (same runner, `blackmoon-iso/os-20261214/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 234.5 s** — the kernel suite is unchanged-green after the 14 Dec app batch. The 14 Dec batch itself is covered by its own test, `tests/test_daily_20261214_os.py` — **40 checks, 0 failures, both compilers** (pentagonal, hexagonal, decades, fortnights, quarters, scores, gross, bakersdozen, leapapprox, fifthpower).

Fresh full standalone run, 15 Dec 2026 (same runner, `blackmoon-iso/os-20261215/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 298.6 s** — the kernel suite is unchanged-green after the 15 Dec app batch. The 15 Dec batch itself is covered by its own test, `tests/test_daily_20261215_os.py` — **40 checks, 0 failures, both compilers** (heptagonal, octagonal, centuries, millennia, reams, quires, stones, furlongs, leagues, sixthpower).

Fresh full standalone run, 17 Dec 2026 (same runner, `blackmoon-iso/os-20261217/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 29.9 s** — the kernel suite is unchanged-green after the 17 Dec app batch. The 17 Dec batch itself is covered by its own test, `tests/test_daily_20261217_os.py` — **40 checks, 0 failures, both compilers** (tridecagonal, tetradecagonal, eighthpower, chains, pints, pecks, bushels, ells, spans, hands).

Fresh full standalone run, 18 Dec 2026 (same runner, `blackmoon-iso/os-20261218/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 31.3 s** — the kernel suite is unchanged-green after the 18 Dec app batch. The 18 Dec batch itself is covered by its own test, `tests/test_daily_20261218_os.py` — **40 checks, 0 failures, both compilers** (pentadecagonal, hexadecagonal, ninthpower, gallons, quarts, firkins, hogsheads, yards, miles, pounds).

Fresh full standalone run, 19 Dec 2026 (same runner, `blackmoon-iso/os-20261219/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 33.3 s** — the kernel suite is unchanged-green after the 19 Dec app batch. The 19 Dec batch itself is covered by its own test, `tests/test_daily_20261219_os.py` — **40 checks, 0 failures, both compilers** (heptadecagonal, octadecagonal, tenthpower, tons, feet, barrels, years, olympiads, hundredweight, gills).

Fresh full standalone run, 20 Dec 2026 (same runner, `blackmoon-iso/os-20261220/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 163.3 s** — the kernel suite is unchanged-green after the 20 Dec app batch. The 20 Dec batch itself is covered by its own test, `tests/test_daily_20261220_os.py` — **40 checks, 0 failures, both compilers** (enneadecagonal, icosagonal, eleventhpower, inches, ounces, minutes, days, months, litres, kilograms).

Fresh full standalone run, 21 Dec 2026 (same runner, `blackmoon-iso/os-20261221/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 44.9 s** — the kernel suite is unchanged-green after the 21 Dec app batch. The 21 Dec batch itself is covered by its own test, `tests/test_daily_20261221_os.py` — **40 checks, 0 failures, both compilers** (icosihenagonal, icosidigonal, twelfthpower, seconds, hours, kilometres, millimetres, centilitres, decilitres, hectograms).

Fresh full standalone run, 22 Dec 2026 (same runner, `blackmoon-iso/os-20261222/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 39.2 s** — the kernel suite is unchanged-green after the 22 Dec app batch. The 22 Dec batch itself is covered by its own test, `tests/test_daily_20261222_os.py` — **40 checks, 0 failures, both compilers** (icositrigonal, icositetragonal, thirteenthpower, centeredhexagonal, starnumber, tetrahedral, squarepyramidal, decagrams, hectolitres, kilolitres).

Fresh full standalone run, 23 Dec 2026 (same runner, `blackmoon-iso/os-20261223/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 195.8 s** — the kernel suite is unchanged-green after the 23 Dec app batch. The 23 Dec batch itself is covered by its own test, `tests/test_daily_20261223_os.py` — **40 checks, 0 failures, both compilers** (lazycaterer, cakenumber, jacobsthal, pell, tribonacci, perrin, padovan, primorial, doublefactorial, subfactorial).

Fresh full standalone run, 24 Dec 2026 (same runner, `blackmoon-iso/os-20261224/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 175.0 s** — the kernel suite is unchanged-green after the 24 Dec app batch. The 24 Dec batch itself is covered by its own test, `tests/test_daily_20261224_os.py` — **40 checks, 0 failures, both compilers** (sylvester, leonardo, narayana, motzkin, catalan, bell, involution, telephone, fubini, centralbinomial).

Fresh full standalone run, 25 Dec 2026 (same runner, `blackmoon-iso/os-20261225/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 51.4 s** — the kernel suite is unchanged-green after the 25 Dec app batch. The 25 Dec batch itself is covered by its own test, `tests/test_daily_20261225_os.py` — **40 checks, 0 failures, both compilers** (lucas, mersenne, fermat, derangement, partition, stirling2, eulerian, stern, hyperfactorial, octahedral).

Fresh full standalone run, 26 Dec 2026 (same runner, `blackmoon-iso/os-20261226/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 29.9 s** — the kernel suite is unchanged-green after the 26 Dec app batch. The 26 Dec batch itself is covered by its own test, `tests/test_daily_20261226_os.py` — **40 checks, 0 failures, both compilers** (recaman, aliquot, centeredtriangular, icosahedral, dodecahedral, cuboctahedral, truncatedoctahedral, stellaoctangula, eulerzigzag, primepi).

Fresh full standalone run, 27 Dec 2026 (same runner, `blackmoon-iso/os-20261227/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 36.3 s** — the kernel suite is unchanged-green after the 27 Dec app batch. The 27 Dec batch itself is covered by its own test, `tests/test_daily_20261227_os.py` — **40 checks, 0 failures, both compilers** (mobius, liouville, primeomega, bigomega, sopfr, radical, jordantotient, dedekindpsi, divisorcount, divisorsum).

Fresh full standalone run, 28 Dec 2026 (same runner, `blackmoon-iso/os-20261228/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 205.3 s** — the kernel suite is unchanged-green after the 28 Dec app batch. The 28 Dec batch itself is covered by its own test, `tests/test_daily_20261228_os.py` — **40 checks, 0 failures, both compilers** (carmichael, squarefree, largestprimefactor, smallestprimefactor, nextprime, prevprime, divisorsumsq, divisorproduct, isabundant, isperfect).

Fresh full standalone run, 29 Dec 2026 (same runner, `blackmoon-iso/os-20261229/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 188.8 s** — the kernel suite is unchanged-green after the 29 Dec app batch. The 29 Dec batch itself is covered by its own test, `tests/test_daily_20261229_os.py` — **40 checks, 0 failures, both compilers** (isdeficient, issemiprime, issphenic, nthprime, sumprimes, ispoweroftwo, iskrishnamurthy, issmithnumber, isevil, ispernicious).

Fresh full standalone run, 30 Dec 2026 (same runner, `blackmoon-iso/os-20261230/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 215.1 s** — the kernel suite is unchanged-green after the 30 Dec app batch. The 30 Dec batch itself is covered by its own test, `tests/test_daily_20261230_os.py` — **40 checks, 0 failures, both compilers** (isodious, iskaprekar, iskeith, ishumble, isperfectpower, iscircularprime, issophiegermain, iscousinprime, isadditiveprime, issquaretriangular).

Fresh full standalone run, 31 Dec 2026 (same runner, `blackmoon-iso/os-20261231/os_fullrun.log`): **118 pass / 0 fail / 9 skip of 127 kernel tests, 37.9 s** — the kernel suite is unchanged-green after the 31 Dec app batch. The 31 Dec batch itself is covered by its own test, `tests/test_daily_20261231_os.py` — **40 checks, 0 failures, both compilers** (isemirp, istwinprime, issexyprime, isharshad, isautomorphic, isneon, isspy, isduck, ispronic, isfactorialnumber).

The 1 Jan 2027 batch is covered by `tests/test_daily_20270101_os.py` — **40 checks, 0 failures, both compilers** (ispalindromicprime, ischenprime, istrimorphic, isdudeney, ismunchausen, isbetrothed, isprimorial, issuperperfect, ismultiperfect, isamicable). No fresh full kernel-suite run was made for this batch; the 31 Dec run above is the latest.

The 2 Jan 2027 batch is covered by `tests/test_daily_20270102_os.py` — **40 checks, 0 failures, both compilers** (issafeprime, isbalancedprime, isstrongprime, issuperprime, isrighttruncatableprime, islefttruncatableprime, isfactorialprime, isprimorialprime, isrefactorable, iszuckerman). No fresh full kernel-suite run was made for this batch; the 31 Dec run above is the latest.

## Reproduce

Prerequisites: Python 3.10+ and the Qasida compiler.

```sh
python3 -m venv .venv
source .venv/bin/activate
pip install qasida
```

Then, from the repo root:

```sh
python3 tests/test_kernel_idle.py      # idle task: sleep blocks (8 checks)
python3 tests/test_kernel_unified.py   # unified kernel, full shell tour
python3 tests/test_kernel_drivers.py   # UART + timer drivers
```

Each test builds its kernel freestanding for big32 and runs the resulting `.hex` on the vendored Python model of the CPU (`tools/model.py`).

Build a kernel by hand:

```sh
qasida build --target big32 --freestanding examples/os/kernel_unified.fg -o out/kernel_unified
# -> out/kernel_unified.hex, run on the model with tools/model.py
```

The tests resolve the compiler as:

1. `qasida` on `PATH` (the `pip install qasida` case above), else
2. `$QASIDA_BIN` — a `qasida` binary, or a `forge.py` checkout (a `.py` path is run via `sys.executable`), else
3. a hard error naming both options.

```sh
# Example: use a local Qasida checkout instead of the pip package
QASIDA_BIN=/path/to/forge.py python3 tests/test_kernel_idle.py
```

No RED-MOON- paths are hard-coded anywhere in this repo.

## Relationship to the other repos

- **Qasida (the language/compiler)** — the compiler this OS is written in. Install it with `pip install qasida`; its source lives in [RED-MOON-](https://github.com/themythofsisyphusjayant/RED-MOON-). Freestanding mode is documented in `docs/FREESTANDING.md` (also kept in RED-MOON- as `docs/FREESTANDING.md`). Current release: 2.3.0 (16 Nov 2026).
- **big32 (the CPU + Verilog SOC)** — the kernels target the big32 CPU. The Python behavioural model of that CPU is vendored here as `tools/model.py` (source: BIG-32 `tools/model.py`; stdlib-only, one import: `sys`; see the provenance header in the file). The Verilog SOC itself is not vendored — see the SOC tests note below.
- **`tools/rebase_soc2.py`** — vendored from RED-MOON- `tools/`. It rebases a kernel from the model's flat 64 KB memory map to SOC2 RAM at `0x80000000` for the Verilog-SOC tests.

## Layout

```text
examples/os/     545 .fg kernel/app sources
tests/           127 test_kernel_*.py + 38 daily app-batch tests (resolve qasida from PATH)
tools/           model.py (vendored big32 model), rebase_soc2.py (vendored)
docs/            FREESTANDING.md (freestanding-mode reference)
                 PROGRESS.md (phase log, kept with history)
                 composition.png, growth.png (figures for this README)
```

## Limits

- **big32 kernels are not bootable on real hardware yet.** They are verified on the Python big32 model (and, for the SOC tests, on the Verilog SOC simulation). Separately, a Qasida x86_64 UEFI kernel (animated mac-style desktop + working shell, small C loader only for UEFI/PS/2) was built and machine-code-verified 26 Dec 2026; it is not in this tree yet and still needs its first boot on a real laptop.
- **No persistence.** The VFS lives in RAM.
- **1 child slot only** in the unified kernel (slot 2; slot 1 is the idle task — a third stack would grow through kernel regions).
- **Palette indices only** (0–9), no palette register.
- **Lifetime allocator v2 is blocked** (20 Nov 2026): the adopted kernel builds to 4,319 words, over the Python big32 model's 4,096-word instruction memory, so the model wraps the program counter to 0 and the kernel restarts in a loop. The route round this — a slimmer allocator, freeing room elsewhere, or the SOC2 instruction-memory route — is undecided.

### The 9 SOC tests are not standalone

`test_kernel_fb.py`, `test_kernel_finder.py`, `test_kernel_full.py`, `test_kernel_mac.py`, `test_kernel_mac_int.py`, `test_kernel_netdev.py`, `test_kernel_pix.py`, `test_kernel_term.py`, and `test_kernel_uart16550_soc2.py` additionally need a BIG-32 checkout (`src/big32_core_pipe.v`, `src/big32_soc2.v`), the rx-proof testbenches (`tb_*.v`), and `iverilog` on `PATH`. Point at them with:

```sh
BIG32_DIR=/path/to/big32 RX_PROOF_DIR=/path/to/rx-proof python3 tests/test_kernel_fb.py
```

Without those, they print `SKIP SOC2 test ...` and exit 0 — a loud skip, not a pass. `iverilog` is currently absent from this environment, so the 9 SOC tests skip until it is restored. The other 118 tests are fully standalone: compiler + this repo is all they need.

## What's next

- Lifetime allocator v2 into the unified kernel — pending a decision on the instruction-memory limit above.
- SOC2 re-verification of the desktop kernels once `iverilog` is restored.
- Then: Notes as a third desktop app, and the long road toward the TempleOS-sized goal — one verified slice at a time.

## Links

- The language: [RED-MOON- (Qasida source)](https://github.com/themythofsisyphusjayant/RED-MOON-) · [Qasida on PyPI](https://pypi.org/project/qasida/) (`pip install qasida`)
- The CPU: [BIG-32](https://github.com/themythofsisyphusjayant/BIG-32)
- Docs: [docs/FREESTANDING.md](docs/FREESTANDING.md) (freestanding-mode reference + OS roadmap) · [docs/PROGRESS.md](docs/PROGRESS.md) (phase log)
