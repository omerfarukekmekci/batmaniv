# batman_hw – BLG422E Project (B.A.T.M.A.N. IV in OMNeT++/INET)

## Group

| Name | Student number |
|---|---|
| Ömer Faruk Ekmekçi  | 150230046 |
| Beyza Kaya | 150240720 |

Tested with OMNeT++ 6.4.0 and INET 4.7.0 (Windows 11, clang64 toolchain shipped with OMNeT++).

## Layout

```
src/batman/Batman.ned            routing module (provided)
src/batman/BatmanRouter.ned      AdhocHost + batman submodule (provided)
src/batman/BatmanPacket.msg      OGM chunk + delayed-send self message (provided)
src/batman/Batman.h / .cc        protocol implementation (Q1, Q2)
src/batman/ControlOverheadMeter  routing-overhead counter for all protocols (provided)
src/batman/RouteChangeMeter      added: counts routing-table changes after warm-up (all
                                 protocols) and records numForwarded of every node (Q3)
simulations/BatmanNetworks.ned   Q1_Chain, Q1_Diamond, Q1_Grid, Q2_Gateway, Q2_Asymmetric, Q3_Mesh (provided)
simulations/Q3Stats.ned          added: Q3_MeshStats = Q3_Mesh + RouteChangeMeter
simulations/omnetpp.ini          all configurations
analysis/analyze.py              produces all plots (95% confidence intervals) and tables
simulations/Q2_Gateway.anf       result analysis file for the OMNeT++ IDE
report/screenshots/              Qtenv, routing table and result analysis screenshots
```

No provided module, gate, parameter, signal or message-field name was changed.

## Build

IDE: File > Import > Existing Projects into Workspace (this folder), tick the INET project
under Project Properties > Project References, then Project > Build Project.

Command line (in the OMNeT++ shell, `mingwenv.cmd` on Windows), with `INET` set to the INET root.
On Windows write the path as `/c/...`, not `C:/...`:

```
export INET=/path/to/inet-4.7.0
cd src
opp_makemake -f --deep -O out -o batman_hw -KINET_PROJ=$INET -DINET_IMPORT \
    -I'$(INET_PROJ)/src' -L'$(INET_PROJ)/src' -l'INET$(D)' --make-so
make MODE=release
```

Windows note: INET 4.7.0 does not export `inet::internal::doResolveExpression` from
`libINET.dll`, so linking any module derived from `inet::SimpleModule` fails with an
undefined symbol. Add `INET_API` in front of the definition in
`$INET/src/inet/common/ModuleMixin.cc` and rebuild INET. Linux and macOS are not affected.

## Running

From `simulations/` (on Windows put `$INET/src` on `PATH` so that `libINET.dll` is found):

```
opp_runall -b1 -j8 opp_run -u Cmdenv -m -l ../src/batman_hw -l $INET/src/INET \
    -n . -n ../src -n $INET/src -c <CONFIG>
```

`-b1` starts every run in its own process. It is needed to reproduce our numbers exactly: when several
runs share one process, the later ones give slightly different results.

| Configuration | Runs | Content |
|---|---|---|
| `Q1_Chain` | 30 | ogmInterval ∈ {0.5, 1, 2} s × 10 seeds |
| `Q1_Diamond` | 10 | 10 seeds |
| `Q1_Grid` | 90 | ogmInterval ∈ {0.5, 1, 2} s × windowSize ∈ {16, 64, 128} × 10 seeds |
| `Q2_Gateway` | 10 | 10 seeds, gw shuts down at t = 60 s |
| `Q2_Asymmetric` | 20 | useAsymmetricPenalty ∈ {false, true} × 10 seeds |
| `Q3_Density` | 120 | 3 protocols × {10, 20, 30, 40} nodes × 10 seeds |
| `Q3_Mobility` | 120 | 3 protocols × max speed {2, 5, 10, 20} m/s × 10 seeds (0 m/s = Q3_Density, 30 nodes) |
| `Q3_Failure` | 30 | 3 protocols × 10 seeds, host[12] shuts down at t = 120 s |
| `Q3_FailureBusiest` | 30 | supplement: as `Q3_Failure`, but the busiest relay (hosts 10–29) of each single run shuts down |
| `Q3_OgmInterval` | 40 | B.A.T.M.A.N., ogmInterval ∈ {0.5, 1, 2, 4} s × 10 seeds |

A single run, e.g. `opp_run -u Cmdenv -l ../src/batman_hw -l $INET/src/INET -n . -n ../src -n $INET/src -c Q1_Diamond -r 0`;
in Qtenv omit `-u Cmdenv`.

Q3 uses separate RNG streams for mobility (rng 1) and traffic (rng 2), so node positions,
trajectories and traffic are identical for the three protocols under the same seed.
The failed relay of `Q3_Failure` (host[12]) is the node with the most forwarded packets
(sum of `numForwarded` over all 30-node `Q3_Density` runs, hosts 10–29, i.e. not a source or sink).

## Analysis

```
cd analysis
python3 analyze.py          # needs numpy, scipy, matplotlib (shipped with OMNeT++ 6)
```

Plots are written to `analysis/plots/`, tables to `analysis/tables_q1_q2_q3.md`.
Every error bar and ± value is the 95% confidence interval of the mean over the seeds.

The submitted archive contains the `.sca` and `.vec` files of seed 0 for each configuration in
`simulations/results/`, and our full tables and plots (all seeds) in `analysis/`. Run all configurations
before `analyze.py` to reproduce them; it overwrites the tables and plots.
