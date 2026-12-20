#!/usr/bin/env python3
"""Temporary instrumentation for #230 (not committed to engine/): logs every successful AI attack's
post-attack state, i.e. which edge of the original's post-attack block (477447..477486) it would take
(MP >= 2 -> order 8 / 00435700; MP < 2 -> the 4774a8 walk), and the class of every dispatched order.
Apply from the worktree root, build cwg2, run s230trace_run.sh, then `git checkout` the file."""
p = 'engine/src/shell/screens/ai_turn_driver.cpp'
s = open(p).read()
trace = ('if (r.ok) {{ const BattleState& st = screen_.model().state; const BattleUnit& u = st.units[size_t(unitIdx)];'
         ' std::cerr << "S230TRACE {tag} cls=" << unitClassOf(u, unitTypes_) << " mp=" << u.mp << " dug=" << u.dugIn'
         ' << " branch=" << (u.men <= 0 ? "gone" : u.mp >= 2 ? "order8" : "walk") << "\\n"; }}\n')
for call, tag in (('screen_.devIssueAttack(ctx, col, row);\n', 'post-attack'),
                  ('screen_.devIssueAttack(ctx, nc, nr);\n', 'post-adjattack')):
    assert call in s
    s = s.replace(call, call + trace.format(tag=tag))
old = '    switch (order.action) {\n        case AiAction::kNoop:'
assert old in s
s = s.replace(old, '    std::cerr << "S230TRACE order cls=" << unitClassOf(*unit, unitTypes_) << " action=" << order.action << "\\n";\n' + old)
open(p, 'w').write(s)
