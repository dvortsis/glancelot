# The code is compiled once before its review counts

**Decided by:** the lead, January 1, 2027.

Each pushed state of the code is compiled once before its review counts, and no packet joins a batch without that. A run that only compiles goes ahead of the other targeted runs in the queue of the gate machine.

**Why:** batch 20 and the view for comparing photos (PR 157) were approved by reading and didn't compile. In batch 20 a call was missed when a type had changed; in PR 157 a constant stood in another namespace. The reviews of both, by eye, didn't find it. Compiling takes some minutes, and finding such a line in a joined batch costs every packet in it a round.

Two more rules from batch 20 are in AGENTS.md:

- **Before a PR is marked ready, its head commit must not carry `[skip ci]`.** GitHub then starts no checks, and nothing says so. That cost 20 minutes.
- **A joined head with a change under `src/worker` runs `diagnostics`.** The list of targeted tests didn't have it, so only the hosted run showed that the decoder had taken in too much. That cost a whole hosted run of almost two hours.
