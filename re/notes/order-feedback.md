# Order feedback (#291, #311, #326)

One presentation lane. Test Rest with a recording hold callback and exercise
the defender's found-hex and flight gates separately before checking clip order.

0044cbf0 selects after a successful human Rest (44ccaf) and pushes 300 at
44ccb7 for 00485680 (44ccbc), before closing the order (44ccc4). The
004b79b0 visibility check always passes for the current player's own human unit.
The idle sweep passes a different command flag and skips the pause.

Dig In (0044cda0, #326) requires success at 004bb9d0. After the regular or
engineer effects, 004b79b0 gates both input_SelectUnitAndSync and the 300 ms
wait at 44ce55. Both seats wait for visible units before the 0044a670 tail.
The port reuses the Rest hold callback, which is empty in headless play.

The 15 call sites of 00485680 include Dig In and
leader assignment (44d6e5, 500 ms). The rest are movement and combat
(425313, 490a24, 490bc1, 49100a, 4911c7, 4921a8, 4967a4, 496945,
496b00, 496dd9) and two other waits (4583da, 473c3b).

Stage 52 input pins R4 and #279 trace 00498be0's found branch. Its test
at 498eb3 uses the command argument, independent of the rout slot. The
Retreat clip at 498f61 uses the defender's starting terrain. Flight through
00497760 adds Rout (497cdc). An early deletion skips only this second clip.
