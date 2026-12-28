# Postflop Solver

A free, open-source GTO poker solver for Windows. It solves heads-up flops, turns and rivers on your graphics card, your processor, or both at once.

![A solved turn: the strategy grid, action frequencies, and combo details for one hand](docs/screenshot.png)

## Get started

1. Press the green **Code** button above, then **Download ZIP**, and unzip it to a normal folder.
2. Double-click `PostflopSolver.exe`. A black window opens, and the solver opens in your browser.
3. Pick a spot from the library or enter your own ranges, choose a board, and press **Solve**.

Keep the black window open while you work. Everything runs on your own computer.

The program isn't signed, so Windows may say it "protected your PC". Choose **More info**, then **Run anyway**, or [build it yourself](#build-it-yourself). If it closes at once on an older computer, use `PostflopSolver_oldcpu.exe`.

## What it does

- **Hold'em flops, turns and rivers**, with every turn and river card solved. Omaha (PLO4, PLO5 and PLO6) runs on the processor.
- **Strategy, EV, equity and EQR views**, plus hand types, draws, equity groups, blockers and an equity chart.
- **Your own bet sizes** for each player and street, with raises, donk bets and an all-in threshold.
- **Dynamic sizing**: the solver tries several turn and river sizes and keeps the best ones.
- **Forced flop bets**, for studying range-bet strategies.
- **Flop lists**: solve one spot on 25, 49, 95 or 184 flops, then browse and sort the results.
- **Built-in 6-max cash ranges** for 2x, 2.5x and 3x opens, 100bb deep.
- **Measured accuracy**: it solves until exploitability is under the target you set, from 2.5% down to 0.25% of the pot on flops.

## Speed

Measured on one laptop: GeForce RTX 4050 (6 GB) and Core i7-13705H, using all 20 threads.

| Seconds per iteration | Processor | Graphics card | Speedup |
|---|---|---|---|
| Turn, 119 MB tree | 0.024 | 0.007 | 3.6x |
| Flop, 2.7 GB tree | 1.14 | 0.35 | 3.3x |
| Detailed flop, 9.1 GB tree | 4.61 | 0.99 | 4.7x |

That Detailed flop took 5 minutes 30 seconds to reach 0.49% of the pot. To compare your own computer, run `GpuTest.bat`.

## What you need

- 64-bit Windows.
- Memory depends on the tree: small ones need well under 1 GB, and the largest need 10 GB or more.
- A graphics card is optional. It has been tested on an NVIDIA card only. Other separate cards with OpenCL drivers may work. Graphics built into the processor are not used.

If a tree is too big for the card, the solver stores the river more compactly, and the processor solves whatever still doesn't fit. Close games first: if the card runs out of memory, solving gets several times slower.

## Limits

- Two players only.
- Rake isn't included in postflop EVs. The built-in preflop ranges were solved with rake.
- It's made for study. Most poker sites ban using a solver while you play.

## How it works

The solver uses discounted counterfactual regret minimization, with exact card removal and suit symmetry. Exploitability comes from a full best response, not an estimate.

On the graphics card, the whole tree stays in the card's memory, and every board at one level of the tree is handled in a single launch. When a tree doesn't fit, the river uses 8-bit numbers with a separate scale for each hand.

| File | What's in it |
|---|---|
| `source/engine.cpp` | Tree building and the processor engine |
| `source/gpu.h`, `source/gpu_kernels.h` | The graphics card engine (OpenCL) |
| `source/app_main.cpp` | The local server and flop-list runs |
| `source/app.js`, `source/index.template.html` | The screens |

## Build it yourself

You need Python 3 on Windows, Mac or Linux:

```
pip install ziglang
cd source
python3 build_page.py
python3 -m ziglang c++ -target x86_64-windows-gnu -mcpu=haswell -O3 -std=c++17 -static -s -w -o ../PostflopSolver.exe app_main.cpp page.cpp -lws2_32 -lshell32
```

`source/BUILD.txt` has the other builds, including a Linux one for testing. `README.txt` has the full manual and version history.

## License

[MIT](LICENSE). The flop lists and OpenCL headers have their own licenses, listed in [THIRD_PARTY.md](THIRD_PARTY.md). Flop subsets by PulseGTO - https://pulsegto.com/flop-subsets
