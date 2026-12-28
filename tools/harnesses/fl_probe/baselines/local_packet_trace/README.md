# Local packet baselines

One file per `regress_*` scenario: the `local_packet` lines (`[probe] local_packet_trace`, see
`tools/harnesses/README.md`) of one run of the scenario, unchanged and in order. They are the
packets rpclocal.dll carried between freelancer.exe and Server.dll with the build in `bin/` at the
time they were recorded. When the type of a packet or a member gets a new name, the name is
replaced here too.

Compare a new run with a baseline:

```
python -m tools.harnesses.fl_probe run tools/harnesses/fl_probe/scenarios/regress_combat.ini --set local_packet_trace=true
python -m tools.harnesses.fl_probe compare-local-packets tools/harnesses/fl_probe/baselines/local_packet_trace/regress_combat.jsonl tools/harnesses/fl_probe/.out/regress_combat/regress_combat.trace.jsonl
```

Regenerate all of them:

```
python -m tools.harnesses.fl_probe suite --set local_packet_trace=true
python -m tools.harnesses.fl_probe save-local-packets tools/harnesses/fl_probe/.out/<scenario>/<scenario>.suite.trace.jsonl tools/harnesses/fl_probe/baselines/local_packet_trace/<scenario>.jsonl
```

(the second command once per scenario).

`regress_repair` always differs in one packet, the character list: it has the time stamp of the auto
save that the run before left in the folder of the scenario. The first run in a tree has no auto save.
