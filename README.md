# batman_hw – BLG422E Homework (B.A.T.M.A.N. IV in OMNeT++/INET)

Tested with OMNeT++ 6.4.0 and INET 4.7.0.

## Layout

```
src/batman/Batman.ned            routing module (parameters, signals, statistics)
src/batman/BatmanRouter.ned      AdhocHost + batman submodule (like INET's AodvRouter)
src/batman/BatmanPacket.msg      OGM chunk + delayed-send self message
src/batman/Batman.h / .cc        protocol implementation
src/batman/ControlOverheadMeter  network-level routing-overhead counter (all protocols)
simulations/BatmanNetworks.ned   Q1_Chain, Q1_Diamond, Q1_Grid, Q2_Gateway, Q2_Asymmetric, Q3_Mesh
simulations/omnetpp.ini          all configurations
```

## Import into the IDE

1. File > Import > Existing Projects into Workspace, select this folder.
2. Project Properties > Project References: tick `inet` (or your INET project name).
3. Project > Build Project.
4. Run `simulations/omnetpp.ini`, choose a configuration.

## Command line

```
cd src && opp_makemake -f --deep -O out -o batman_hw -KINET_PROJ=<path-to-inet> \
    -DINET_IMPORT -I'$(INET_PROJ)/src' -L'$(INET_PROJ)/src' -l'INET$(D)' --make-so && make
cd ../simulations
opp_run -u Cmdenv -l ../src/batman_hw -l <path-to-inet>/src/INET \
    -n .:../src:<path-to-inet>/src/inet -c Q1_Chain -r 0
```
