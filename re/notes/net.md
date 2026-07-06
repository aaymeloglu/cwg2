# Net + util lane — coverage sweep and the determinism-relevant net machinery

Closes the two unowned clusters flagged since Task 9 (clusters.md "Unowned
clusters"). Deliberately small scope, user-approved 2026-07-06: tag every
still-unclaimed function in the net and util module spans, and *name only* the
machinery that feeds the replay/determinism seam (command-record transport,
RNG seed handshake, the modem debug logs). Addresses/constants/paraphrase
only; no decompiled bodies.

**Scope boundary (explicit): the DirectPlay and modem wire protocols are
deliberately unmapped.** Session/lobby negotiation (Network.c DPLAYX calls),
the patconn.c connection state machine, and the byte-level modem ack/retry
protocol get tag-only rows so Stage 3 coverage closes, but their internals are
out of Stage 3 scope — this lane closes *coverage*, not the protocol. A port
that only supports hot-seat/replay needs none of it; a port that wants
multiplayer needs a protocol lane later.

## Module/span table

Spans are [module's first assert-anchored function, next module's first), from
strings.txt `D:\gbcw\...` paths — same method as clusters.md. "claimed
elsewhere" = rows already owned by earlier lanes (left in place).

| module | span | funcs | named here | tag-only here | claimed elsewhere |
|---|---|---|---|---|---|
| Network.c | `004023d0`–`00403650` | 22 | 8 | 13 | 1 (crt.tsv thunk `00402ab0`) |
| Modem03.c | `00456930`–`00459100` | 29 | 5 | 19 | 5 (campaign.tsv ×4, av.tsv ×1) |
| Modem02.c | `0047d490`–`0047f660` | 26 | 8 | 18 | 0 |
| Modem01.c | `004a1550`–`004a1a80` | 10 | 0 | 10 | 0 |
| patconn.c | `004a1a80`–`004a6e70` | 34 | 0 | 31 | 3 (campaign.tsv ×2, loader.tsv ×1) |
| SUPPORT.C (`util`) | `00483c90`–`00486fb0` | 65 | 4 | 53 | 8 (crt.tsv ×3 incl. rng trio, campaign.tsv ×3, av.tsv ×2) |

Plus rows outside these spans (below): named `00402350` (reclaimed from
ui.tsv) and `004c9200` (FORMULA.C region, combat tag), and — added in the
Task 18.5 review — four tag-only SIGS rows `004b6700`/`004b6820`/`004b68b0`/
`004b68f0` (reclaimed from ui.tsv, DIALOG.C span estimate). net.tsv total:
175 rows, 27 named, 148 tag-only.

## The command-record transport (the replay seam's remote half)

av.md established the local half: all player actions become 100-byte letter-
tagged records in `g_CommandQueue`, dispatched by `input_ProcessCommandQueue`
(`0044bd20`), with a `GetTickCount` stamp at record +8 that doubles as the
per-command `rng_SrandCrt` seed (rng.md). This lane pins the remote half —
Network.c is a thin record transport with one mode global:

**`g_NetTransportMode` (`005862c4`): 2 = play-by-email file, 3/4 = DirectPlay,
5 = SIGS TCP (Sierra Internet Gaming System).** (`temp.pbm` is *play-by-mail*,
not "playback": the writer asserts on the leaked original name `gEmailFile`.)

- Send: `input_EnqueueCommand` (`0044b930`) → `net_SendRecord` (`00402350`) —
  every locally queued record is mirrored out verbatim. Mode 2 →
  `net_EmailSendRecord` (`004025b0`, caches 'G' subtypes 2/3, flushes on 6) →
  `net_EmailWriteRecord` (`004023d0`, 6-bit+0x3a ASCII armor, 2 lines per
  record); mode 3 → `net_DPlaySendRecord` (`004026a0`, vtbl +0x68); mode 5 →
  `net_CommSendRecord` (`004026e0`, SIGS `SendTCPPointMessage`). Mode 4 sends
  nothing (receive-only side of a DPlay pairing; not chased further —
  protocol boundary).
- Receive: `input_PumpRemoteCommands` (`0044ba30`) → `net_ReceiveRecord`
  (`00402700`). Mode 2 → `net_EmailReadRecord` (`00402760`, reads/de-armors
  `temp.pbm`); 3/4 → `net_DPlayReceiveRecord` (`00402940`, vtbl +0x64,
  grow-on-`0x8877001e`, maps sender DPID → player index via
  `g_DPlayPlayerIds`); 5 → `net_CommReceiveRecord` (`00402a40`).

Because records cross the wire byte-intact, both machines dispatch identical
records with identical +8 seeds — confirming rng.md's stream-2 resync story
end-to-end. The email path shows the same records also serialize to disk,
i.e. the record stream alone is replay-sufficient for the reseeded types.

Mode 5's byte layer is **SIGS — the Sierra Internet Gaming System DLL**,
loaded at runtime and bound by `GetProcAddress` in `004b64d0` (proc-name
strings `InitializeDLL`/`SendTCPMessage`/`RecvTCPMessage`/`PeekForTCPMessage`/
`CheckGameConnectStatus`/`GetGatheringPlaceHwnd`…, debug strings
`CSigsSession::Close`/`Unloading SIGS DLL`). It sits between DIALOG.C's last
assert and PLAYMODE.C, so Task 9's span estimate bucketed it into ui. The
four functions the record transport calls directly were dispute-moved ui→net
in the Task 18.5 review (`004b6700` session close, `004b6820`
Peek/RecvTCPMessage read loop, `004b68b0` SendTCPPointMessage trampoline,
`004b68f0` CheckGameConnectStatus); the rest of the SIGS cluster
(`004b64d0` binder + remaining `004fc9xx` trampolines, roughly
`004b64d0`–`004b6970`) keeps its ui tag-only rows — see open questions.

## The modem game-message layer (seed sync + turn handshake)

Distinct from the record transport: Modem02/03.c speak a typed-message
protocol over `g_ModemPort` (leaked name `modem_port`, `00518330`).

- Build/send: `net_SendModemMessage` (`0047d490`) → `net_BuildModemMessage`
  (`004575f0`, fills `g_ModemSendPacket` `00518370`, XOR checksum) →
  `net_TransmitPacket` (`0047d650`, per-byte loop, ESC abort).
- Receive/apply: idle pump `net_IdleNetPump` (`004581f0`, gated
  `g_ModemGameActive`) → `net_PumpModemPackets` (`004580d0`) →
  `net_ReceiveModemPacket` (`0047d860`, ack/nak loop) →
  `net_DispatchModemMessage` (`00456930`, switch on `g_ModemMsgType`).
- **Seed handshake (msg 0x2b)**, matching rng.md exactly: builder draws
  `(rng_RandCrt()*30000)>>15`, calls `rng_SrandGame`, packs seed + game-option
  bytes; dispatcher case 0x2b reassembles from `g_ModemRecvPayload`
  (`0051835c`/`00518360`) into `_DAT_005037d8` and calls `rng_SrandGame` —
  after it both machines share combat stream 1.
- **Turn handshake:** dispatcher case 0x13 applies a remote turn-advance via
  `state_AdvanceTurnLocal`; cases 0x19/0x1a stage battle setup into the
  `005037xx` globals; cases 5/0x11 → `net_ReceiveSavedGame` (`00458630`);
  case 10 is the net exit through phases 0x3d6/0x3d7 (state.md).
- **Debug logs** (selector `g_ModemLogMode` `005f4d90`):
  `net_AppendModemDebugLog` (`0047ec10`, flag==0) is the packet trace + live
  seed dump — rng.md's desync detector, sole `rng_GetSeedGame` caller;
  `net_AppendMouseClkLog` (`0047f590`, flag!=0) writes the `mouse.clk`
  click/message log (av.md).

## Named outside the net spans

- `00402350` `net_SendRecord` — **reclaimed from ui.tsv** (dispute rule). It
  sits just below Network.c's first assert function `004023d0`, so Task 9's
  boundary estimate bucketed it into PLAYEDIT.C/ui; its body switches on
  `g_NetTransportMode` and calls only Network.c senders, and its sole caller
  is `input_EnqueueCommand`. The ui.tsv tag-only row was deleted; the named
  row (with reclassification note) lives in net.tsv.
- `004c9200` `combat_MyRandom` (`combat` tag) — the unclaimed stream-1 caller
  flagged in rng.md's open items. Leaked name `f_my_random` in its trace
  strings; a d10 table roll off `rng_RandGame`, with a one-shot
  `g_fixed_random` (`004fdc2c`) override returning 100 — the flag self-clears
  before the forced roll and is set from a *parameter* of both
  `fire_power_attack_calc` variants (`combat_FirePowerAttackCalc` `004c6240`
  and drlform.c twin `00468ae0`), i.e. a live gameplay path, not debug-only. Filed here because rng.md assigned it
  to this lane; tagged combat (FORMULA.C region).
- SUPPORT.C: four helpers named because they anchor everyone's evidence
  chains: `util_AssertFail` (`004842c0`, the sink of every leaked `__FILE__`
  assert), `util_DebugMessage` (`00483c90`), `util_ShowMessage` (`00483da0`),
  `util_DelayMs` (`00485980`). The other 53 SUPPORT.C functions stay
  tag-only `util` per the clusters.md decision (absorbed by callers).

## Handoffs / rows that live elsewhere (verified, left in place)

- `00458960` (modm%04d.sav name allocator) — net-tagged row in
  **campaign.tsv**; also `00458d30`/`00458f60`/`00459080` (campaign) and
  `00458ec0` (av.tsv endgame smk) inside the Modem03.c span.
- patconn.c span: `004a6590`/`004a6810` (campaign.tsv, deantest.btl) and
  `004a6980` (loader.tsv).
- SUPPORT.C span: rng trio `00486a90`/`00486aa0`/`00486ad0` (crt.tsv, rng
  tag), `00484350`/`00484660` (av.tsv), `00485380`/`00485480`/`00486960`
  (campaign.tsv).
- `chatWind.c` stays ui (clusters.md); `g_ModemGameActive` (`00518338`) stays
  in the state lane's globals.

## Open questions

- The rest of the SIGS cluster (`004b64d0` GetProcAddress binder and the
  remaining `004fc9xx` trampolines, ~`004b64d0`–`004b6970`) still carries ui
  tag-only rows from the DIALOG.C span estimate; only the four functions the
  record transport calls were dispute-moved here. Phase 3 should re-tag the
  rest as a block once the cluster's exact extent is walked (SIGS lobby
  internals are protocol-boundary material either way). (Resolved in Task 21:
  the remaining 8 rows `004b64d0`–`004b6970` dispute-moved ui→net as a block.)
- `net_SendRecord` mode 4 sends nothing while receive handles 3 and 4 alike —
  presumed host/guest asymmetry, unverified (protocol boundary).
- Dispatcher case 8 edits a dialog item (0x41d) with received text (player
  name exchange?) — left uncharacterized.
- `00427990` (Combat.c span, unclaimed) is the keyed trace logger behind the
  `f_*` leaked-name strings (shares the `strlen(szBuf) < 2048` assert with
  `net_AppendModemDebugLog`); naming it would harvest many original function
  names — flagged for Phase 3, not chased here.
- Whether `0047f570` (`net_CanSendPacketType`, stub returning 1) was a
  phase-gate stubbed out at ship time — the failure branch in
  `net_SendModemMessage` is dead code as compiled.
