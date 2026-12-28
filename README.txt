POSTFLOP SOLVER - desktop app
=============================

The top right of the setup screen should say "v35", your graphics card and your core count.

Start it
--------
1. Unzip to a normal folder.
2. Double-click PostflopSolver.exe.
   A black window opens and your browser opens the solver.
   If the browser does not open by itself, type the address shown in the
   black window (http://localhost:8777/) into Chrome or Edge.
3. Keep the black window open while you use the solver. Close it to quit.

If Windows shows "Windows protected your PC", choose More info, then
Run anyway. If the program closes at once with an "illegal instruction"
error, use PostflopSolver_oldcpu.exe.

Moving from v29: if you already started a flop-list run in the v29 folder,
move its "solves" folder into this folder (or run the .bat here and it
starts fresh). The saved files and the solving engine are the same as v29.

New in v35: bigger trees on the graphics card
---------------------------------------------
When a flop tree is too big for the card, the river is now stored in less than
half the space, so far more of it runs on the card. The solver only does this
when it has to; the line under the title says "compact storage" when it does.
Exploitability is still measured on the strategies you see.
Close games and other programs that use the graphics card before a big solve:
if the card's memory runs over, it slows down about four times.

New in v34: solving on the graphics card
----------------------------------------
Setup screen, "Solve on": Graphics card (the default when there is one) or
Processor. Flop and turn solves, re-solved turns and flop lists all use it.
Omaha and single rivers always use the processor.
- While it solves, the line under the title says what it is running on.
- A tree bigger than the card's memory still works: the part that does not fit
  is solved by the processor at the same time, so it gains less speed.
- If the card cannot be used, the solve runs on the processor and says why.
- If the card stops in the middle of a solve, switch to Processor and solve again.
Speed test: double-click GpuTest.bat. It times the same spots on the processor
and on the card and writes gpu_test_result.txt.
Saved solves from v29 to v32 still open.

New in v32: a faster engine
---------------------------
Nothing on screen changes. Three changes inside the solving engine:
- Flop solves finish in about 6% fewer iterations (the "strategy power"
  setting, dcfr_g, is now 5 in place of 3). EVs are the same.
- Flop solves run about 3% faster per iteration.
- PostflopSolver_oldcpu.exe gets the first change only.
Tested: with dcfr_g set back to 3, v32 saves exactly the same solve as v31.
Your saved solves and flop-list runs from v29 and v31 still open; move the
"solves" folder into this folder to keep a run going.
The phone app is unchanged (still v31, dcfr_g 3).

New in v31: everything in one build
-----------------------------------
The phone app and this app are now built from one set of code, so both
have the same screens and options. Added to the desktop:
- MTT ranges. "Library" opens Ranges with a Cash / MTT switch at the top.
  MTT: stack, then Open / Vs open / Blind vs blind / Multiway / Hand calcs,
  then the situation and position. "Use in the solver" loads a ready-made
  spot or sends the chart to one player.
- Sizes you pick for one solve. After you pick a turn or river card:
  "sizes you pick" opens a box per player and street; the solve uses
  exactly those. A turn or river solve on screen has "Re-solve this turn
  (river) with sizes you pick". This also works inside a saved flop.
- Back goes one card back: from a river to its turn, from a turn to the
  flop, without solving anything again.
- Dynamic sizing has two river boxes: "keep one size only" and "keep
  all-in as well".
- Defaults: 3 raises per street (bet, raise, 3-bet, 4-bet) and flop raises
  of 60 and all-in. Your saved settings switch over once, the first time
  v31 opens; change them back under Edit sizes if you want. On BTN open,
  BB call the full tree grows from about 8.5 GB to about 9.1 GB.

New in v29: flop lists and saved solves
---------------------------------------
Solve one spot on a whole list of flops and keep every result.

Start the run that is already set up (BTN open, BB call, 2.5x pack; BTN bets
50% with its whole range; 184 flops):
1. Close other heavy programs. Plug the laptop in.
2. Double-click RunFlops_BTNvBB_rangebet_b50.bat.
   A black window opens and lists each flop as it is solved and saved.
3. Leave it running. It keeps the computer awake by itself.
   To stop, close the black window. To carry on later, double-click the
   same file again: finished flops are kept and it starts at the next one.
Each flop needs about 2.7 GB of memory while it is being solved.

Look at the results:
1. Double-click PostflopSolver.exe (this works while the run is still going,
   but solving something else at the same time slows the run down).
2. On the setup screen tap "Saved solves".
   - The table lists every saved flop: weight, EV for both players, and how
     the chosen flop decision is played. Tap a column to sort. The chips
     above it filter by texture (paired, monotone, ace high and so on).
   - The bar above the table is the whole list added up, each flop counted
     by how often it is dealt.
   - Tap a flop to open it. The flop and every turn card are there at once.
     When you pick a river card, that river is solved on the spot with the
     run's own bet sizes (a second or two) and opens like any other solve.

Start a different run from the app:
1. Set up the spot, ranges and sizes on the setup screen as for a normal
   solve. Tick "Force ... to bet the flop" for a range-bet study.
2. Tap "Run a flop list", pick 25, 49, 95 or 184 flops, name it, Start.
   The app first checks that one flop fits under the memory limit.

Where things are kept:
  solves\<run name>\          one .pfs file per flop
  solves\<run name>\report.csv  every flop and the weighted totals, opens in Excel
With turns saved a flop takes about 18 MB; untick "Save every turn" (or
set run_save_turns = 0 in the job file) for files under 1 MB that hold the
flop only.

The job file (BTNvBB_SRP_rangebet_b50.job.txt) is plain text. You can change
the sizes, the accuracy target (run_target) or the list (run_flops) in
Notepad. If you change the spot, also change run_name so the new results go
to their own folder.

Flop lists: "Flop subsets by PulseGTO - https://pulsegto.com/flop-subsets"
(CC BY 4.0). The weights say how many of the 22,100 possible flops each one
stands for.

New in v28: Omaha
-----------------
Pick the game at the top of the setup screen: NL Hold'em, PLO4, PLO5 or PLO6.
Each game keeps its own ranges, sizes, pot and stack.
- Pot-limit betting: no bet or raise is bigger than the pot.
- Hands use exactly two hole cards with three board cards.
- Ranges are typed or pasted as text (tap Edit on a range):
    AhKhQsJs      one exact hand
    AA**          every hand with two aces (* is any card)
    KQJT          every suit combination of those ranks
    AA**$ds       add $ds, $ss or $r for double-suited, single-suited, rainbow
    KQJ*:0.5      add :0.5 for a weight
  Separate entries with commas or new lines. For PLO5 use five symbols
  (AA***), for PLO6 six.
- Results show a searchable, sortable list of hands in place of the 13x13
  grid, plus hand types, draws, equity groups, blockers and the equity chart.
- Rivers and turns are solved hand by hand, exactly. A flop solve only fits
  in memory with narrow ranges; the Solve screen says how much it needs.
- The preflop library is Hold'em only for now.

What it is
----------
The same app as on your phone (setup screen, range library, cash
sizes, donk checkboxes, force-bet and dynamic sizing options, Fast / Balanced /
Detailed flop trees, every result tab), but the solving is done by a native
engine on this computer:
- uses all your cores and up to 80% of your RAM
- "Detailed" is the default: the whole tree is solved in one go when it
  fits in memory, with your full turn and river sizes
- several flop bet sizes at once: tap b30 / b50 / b75 on or off
- rivers of a flop solve open straight away, with no extra solve

Memory for BTN open, BB call with your cash sizes (compressed storage):
  one flop size      about 8.6 GB
  two flop sizes     about 11 GB
  three flop sizes   about 14 GB
If a tree does not fit under the memory limit, the app uses the richest
lighter tree that does and tells you what it left out.

Not in this app yet: 3-way solving. The earlier command-line solver still
handles 3-way spots. The preflop solver is a separate program.

The "source" folder
-------------------
One set of code for both apps. app.js, app.css and index.template.html are
shared. build_page.py makes the desktop page (then compile app_main.cpp and
page.cpp); build_phone.py makes the phone index.html with the phone engines
in phone_engine. The mtt folder holds the MTT range data and the script
that adds it during both builds. BUILD.txt has the exact build commands.
