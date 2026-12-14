package batman_hw.simulations;

import batman_hw.batman.BatmanRouter;
import batman_hw.batman.ControlOverheadMeter;
import inet.common.scenario.ScenarioManager;
import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.contract.INetworkNode;
import inet.node.ethernet.EthernetSwitch;
import inet.node.inet.StandardHost;
import inet.physicallayer.wireless.ieee80211.packetlevel.Ieee80211ScalarRadioMedium;

//
// Common parts of every scenario. Mesh interfaces get 10.0.0.x/24.
// The configurator adds no automatic routes: the routing protocol must do it.
//
network MeshBase
{
    parameters:
        @display("bgb=1000,1000");
    submodules:
        radioMedium: Ieee80211ScalarRadioMedium {
            @display("p=50,50");
        }
        configurator: Ipv4NetworkConfigurator {
            addStaticRoutes = false;
            config = default(xml("<config><interface hosts='**' names='wlan*' address='10.0.0.x' netmask='255.255.255.0'/></config>"));
            @display("p=50,120");
        }
        scenarioManager: ScenarioManager {
            @display("p=50,190");
        }
        overheadMeter: ControlOverheadMeter {
            @display("p=50,260");
        }
}

// Q1: 6 nodes in a line, 100 m spacing
network Q1_Chain extends MeshBase
{
    submodules:
        node[6]: BatmanRouter {
            @display("p=100,400,r,150");
        }
}

// Q1: A-B-D is short (2 hops) but B-D is 220 m, near the edge of the radio range (lossy);
//     A-C1-C2-D is longer (3 hops) with clean links.
network Q1_Diamond extends MeshBase
{
    submodules:
        A: BatmanRouter;
        B: BatmanRouter;
        C1: BatmanRouter;
        C2: BatmanRouter;
        D: BatmanRouter;
}

// Q1: 5 x 5 grid
network Q1_Grid extends MeshBase
{
    submodules:
        node[25]: BatmanRouter;
}

// Q2.1: gateway announces a wired LAN (10.1.0.0/24) into the mesh
network Q2_Gateway extends MeshBase
{
    submodules:
        node[7]: BatmanRouter;
        gw: BatmanRouter {
            numEthInterfaces = 1;
        }
        switch: EthernetSwitch {
            @display("p=900,250");
        }
        lanHost[2]: StandardHost {
            @display("p=950,150,c,200");
        }
    connections:
        gw.ethg[0] <--> { datarate = 100Mbps; delay = 1us; } <--> switch.ethg++;
        for i=0..1 {
            lanHost[i].ethg++ <--> { datarate = 100Mbps; delay = 1us; } <--> switch.ethg++;
        }
}

// Q2.2: node[1] transmits with reduced power (asymmetric link node[0] <-> node[1]),
//       node[2] is an alternative relay
network Q2_Asymmetric extends MeshBase
{
    submodules:
        node[3]: BatmanRouter;
}

// Q3: comparison of routing protocols
network Q3_Mesh extends MeshBase
{
    parameters:
        int numHosts;
        string routerType = default("BatmanRouter");
    submodules:
        host[numHosts]: <routerType> like INetworkNode;
}
