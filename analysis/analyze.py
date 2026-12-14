#!/usr/bin/env python3
"""
Analysis of the batman_hw experiments (Q1, Q2, Q3).

Reads the .sca/.vec files in ../simulations/results, writes plots to
plots/ and tables to tables.md. All error bars are 95% confidence intervals
of the mean over the seeds (Student t distribution).

Usage (from the analysis folder, in the OMNeT++ shell):
    python3 analyze.py            # everything
    python3 analyze.py q1 q3      # selected parts
"""
import glob
import math
import os
import shlex
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from scipy import stats

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "..", "simulations", "results")
PLOTS = os.path.join(HERE, "plots")
os.makedirs(PLOTS, exist_ok=True)
TABLES = []          # markdown fragments for tables.md
WARMUP = 30.0        # Q3 warm-up
Q3_DURATION = 300.0 - WARMUP

ROUTER_NAMES = {
    "batman_hw.batman.BatmanRouter": "B.A.T.M.A.N.",
    "inet.node.aodv.AodvRouter": "AODV",
    "inet.node.dsdv.DsdvRouter": "DSDV",
}
ROUTER_ORDER = ["B.A.T.M.A.N.", "AODV", "DSDV"]
COLORS = {"B.A.T.M.A.N.": "#1f77b4", "AODV": "#ff7f0e", "DSDV": "#2ca02c"}


# --------------------------------------------------------------------------
# result file parsing
# --------------------------------------------------------------------------
class Run:
    def __init__(self, path):
        self.path = path
        self.attrs = {}
        self.itervars = {}
        self.scalars = {}    # (module, name) -> value; statistic fields as name:field
        self._parse_sca()

    def _parse_sca(self):
        stat = None
        with open(self.path, encoding="utf-8") as f:
            for line in f:
                if not line.strip():
                    continue
                kind = line[:line.find(" ")]
                if kind not in ("attr", "itervar", "scalar", "statistic", "field"):
                    continue
                tok = shlex.split(line) if '"' in line else line.split()
                if kind == "attr":
                    self.attrs[tok[1]] = tok[2] if len(tok) > 2 else ""
                elif kind == "itervar":
                    self.itervars[tok[1]] = tok[2]
                elif kind == "scalar":
                    self.scalars[(tok[1], tok[2])] = _num(tok[3])
                    stat = None
                elif kind == "statistic":
                    stat = (tok[1], tok[2])
                elif kind == "field" and stat is not None:
                    self.scalars[(stat[0], stat[1] + ":" + tok[1])] = _num(tok[2])
        self.config = self.attrs.get("configname")
        self.rep = int(self.attrs.get("repetition", 0))

    def get(self, module, name, default=float("nan")):
        return self.scalars.get((module, name), default)

    def find(self, module_suffix, name):
        """all (module, value) whose module ends with module_suffix and name matches"""
        return [(m, v) for (m, n), v in self.scalars.items() if n == name and m.endswith(module_suffix)]

    def vectors(self, wanted):
        """wanted(module, name) -> bool; returns {(module, name): (times, values)}"""
        vec = self.path[:-4] + ".vec"
        if not os.path.exists(vec):
            return {}
        ids = {}
        data = defaultdict(lambda: ([], []))
        with open(vec, encoding="utf-8") as f:
            for line in f:
                c = line[0] if line else ""
                if c.isdigit():
                    p = line.split()
                    vid = int(p[0])
                    if vid in ids:
                        t, v = data[ids[vid]]
                        t.append(float(p[2]))
                        v.append(float(p[3]))
                elif line.startswith("vector "):
                    tok = shlex.split(line)
                    if wanted(tok[2], tok[3]):
                        ids[int(tok[1])] = (tok[2], tok[3])
        return {k: (np.array(t), np.array(v)) for k, (t, v) in data.items()}


def _num(s):
    try:
        return float(s)
    except ValueError:
        return float("nan")


def load(config):
    runs = [Run(p) for p in sorted(glob.glob(os.path.join(RESULTS, config + "-*.sca")))]
    runs = [r for r in runs if r.config == config]
    print(f"{config}: {len(runs)} runs")
    return runs


def ci95(values):
    """mean and half-width of the 95% confidence interval (nan if there is only one value)"""
    a = np.array([v for v in values if v is not None and not math.isnan(v)], dtype=float)
    n = len(a)
    if n == 0:
        return float("nan"), float("nan"), 0
    if n == 1:
        return a[0], float("nan"), 1     # no interval can be given for a single value
    h = stats.t.ppf(0.975, n - 1) * a.std(ddof=1) / math.sqrt(n)
    return a.mean(), h, n


def fmt(m, h, digits=2):
    if math.isnan(m):
        return "n/a"
    if math.isnan(h):
        return f"{m:.{digits}f} (one seed, no CI)"
    return f"{m:.{digits}f} ± {h:.{digits}f}"


def table(title, header, rows):
    s = [f"### {title}", "", "| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    for r in rows:
        s.append("| " + " | ".join(str(x) for x in r) + " |")
    TABLES.append("\n".join(s) + "\n")


def errorbar_plot(fname, title, xlabel, ylabel, series, xticks=None, logy=False):
    """series: {label: (xs, means, halfwidths)}"""
    plt.figure(figsize=(6, 4))
    for label, (xs, ms, hs) in series.items():
        plt.errorbar(xs, ms, yerr=hs, marker="o", capsize=4, label=label, color=COLORS.get(label))
    plt.title(title)
    plt.xlabel(xlabel)
    plt.ylabel(ylabel)
    if xticks is not None:
        plt.xticks(xticks)
    if logy:
        plt.yscale("log")
    plt.grid(True, alpha=0.3)
    if len(series) > 1:
        plt.legend()
    plt.tight_layout()
    plt.savefig(os.path.join(PLOTS, fname), dpi=150)
    plt.close()


def node_of(module):
    """'Q1_Chain.node[3].batman' -> 'node[3]'"""
    return module.split(".")[1]


def convergence_time(run, num_nodes):
    """time at which every node first has a route to every other node (from routeChanged vectors)"""
    vecs = run.vectors(lambda m, n: m.endswith(".batman") and n == "routeChanged:vector")
    if len(vecs) < num_nodes:
        return float("nan")
    worst = 0.0
    for (m, n), (t, v) in vecs.items():
        count = np.cumsum(np.where(v == 0, 1, np.where(v == 2, -1, 0)))
        full = np.nonzero(count >= num_nodes - 1)[0]
        if len(full) == 0:
            return float("nan")
        worst = max(worst, t[full[0]])
    return worst


# --------------------------------------------------------------------------
# Q1
# --------------------------------------------------------------------------
def q1_chain():
    runs = load("Q1_Chain")
    by = defaultdict(list)
    for r in runs:
        by[float(r.itervars["ogmInterval"])].append(convergence_time(r, 6))
    xs = sorted(by)
    res = [ci95(by[x]) for x in xs]
    errorbar_plot("q1_chain_convergence.png", "Q1_Chain: convergence time (6 nodes)",
                  "ogmInterval [s]", "convergence time [s]",
                  {"B.A.T.M.A.N.": (xs, [m for m, h, n in res], [h for m, h, n in res])}, xticks=xs)
    table("Q1_Chain – convergence time (all nodes have routes to all others)",
          ["ogmInterval [s]", "convergence [s] (mean ± 95% CI)", "convergence / ogmInterval", "seeds"],
          [(x, fmt(m, h), f"{m / x:.2f}", n) for x, (m, h, n) in zip(xs, res)])


def q1_diamond():
    runs = load("Q1_Diamond")
    names = {"10.0.0.1": "A", "10.0.0.2": "B", "10.0.0.3": "C1", "10.0.0.4": "C2", "10.0.0.5": "D"}
    hops = defaultdict(int)
    vals = defaultdict(list)
    for r in runs:
        nh = r.get("Q1_Diamond.A.batman", "route 10.0.0.5 nextHop lastOctet")
        hops[names.get(f"10.0.0.{int(nh)}", "none") if not math.isnan(nh) else "none"] += 1
        bnh = r.get("Q1_Diamond.B.batman", "route 10.0.0.5 nextHop lastOctet")
        vals["B next hop to D is D (direct)"].append(1.0 if bnh == 5 else 0.0)
        sent = r.get("Q1_Diamond.A.app[0]", "packetSent:count")
        recv = r.get("Q1_Diamond.D.app[0]", "packetReceived:count")
        vals["PDR A->D"].append(recv / sent if sent else float("nan"))
        vals["delay A->D [ms]"].append(1000 * r.get("Q1_Diamond.D.app[0]", "endToEndDelay:histogram:mean"))
        vals["route TQ A->D"].append(r.get("Q1_Diamond.A.batman", "route 10.0.0.5 tq"))
        for via in ("2", "3"):
            vals[f"A: avg path TQ to D via {names['10.0.0.' + via]}"].append(
                r.get("Q1_Diamond.A.batman", f"avgTq 10.0.0.5 via 10.0.0.{via}"))
        for via in ("4", "5"):
            vals[f"B: avg path TQ to D via {names['10.0.0.' + via]}"].append(
                r.get("Q1_Diamond.B.batman", f"avgTq 10.0.0.5 via 10.0.0.{via}"))
        for a, b in (("A", "2"), ("A", "3"), ("B", "5"), ("C1", "4"), ("C2", "5")):
            vals[f"TQ_local {a}->{names['10.0.0.' + b]} (mean over run)"].append(
                r.get(f"Q1_Diamond.{a}.batman", f"localTqMean 10.0.0.{b}"))
    rows = [(k, fmt(*ci95(v)[:2])) for k, v in vals.items()]
    rows.insert(0, ("A's next hop toward D (runs)", ", ".join(f"{k}: {v}" for k, v in sorted(hops.items()))))
    rows.insert(1, ("Path a hop-count protocol (RIP) would choose", "A–B–D (2 hops)"))
    table("Q1_Diamond – path choice, TQ values and A→D flow (10 seeds)", ["quantity", "value (mean ± 95% CI)"], rows)


def q1_grid():
    runs = load("Q1_Grid")
    over = defaultdict(list)
    conv = defaultdict(list)
    for r in runs:
        key = (float(r.itervars["ogmInterval"]), int(r.itervars["windowSize"]))
        per_node = [v for m, v in r.find(".batman", "controlBytesSent:sum")]
        over[key].append(np.mean(per_node) / 60.0)
        conv[key].append(convergence_time(r, 25))
    ints = sorted({k[0] for k in over})
    wins = sorted({k[1] for k in over})
    series, cseries, rows = {}, {}, []
    for w in wins:
        res = [ci95(over[(i, w)]) for i in ints]
        cres = [ci95(conv[(i, w)]) for i in ints]
        series[f"windowSize={w}"] = (ints, [m for m, h, n in res], [h for m, h, n in res])
        cseries[f"windowSize={w}"] = (ints, [m for m, h, n in cres], [h for m, h, n in cres])
        for i, (m, h, n), (cm, ch, cn) in zip(ints, res, cres):
            rows.append((i, w, fmt(m, h, 1), fmt(cm, ch), n))
    errorbar_plot("q1_grid_overhead.png", "Q1_Grid: OGM overhead per node (5x5)", "ogmInterval [s]",
                  "bytes/s per node", series, xticks=ints)
    errorbar_plot("q1_grid_convergence.png", "Q1_Grid: convergence time (5x5)", "ogmInterval [s]",
                  "convergence time [s]", cseries, xticks=ints)
    table("Q1_Grid – overhead and convergence", ["ogmInterval [s]", "windowSize", "bytes/s per node",
                                                 "convergence [s]", "seeds"], rows)


# --------------------------------------------------------------------------
# Q2
# --------------------------------------------------------------------------
def q2_gateway():
    runs = load("Q2_Gateway")
    rows = []
    before, after, rtts = [], [], []
    for r in runs:
        v = r.vectors(lambda m, n: m == "Q2_Gateway.node[0].app[0]" and n in ("rtt:vector", "numLost:vector"))
        t, rtt = v.get(("Q2_Gateway.node[0].app[0]", "rtt:vector"), (np.array([]), np.array([])))
        before.append(np.sum(t < 60))
        after.append(np.sum(t >= 60))
        rtts.append(1000 * np.mean(rtt[t < 60]) if np.any(t < 60) else float("nan"))   # one mean per seed
        if r.rep == 0:
            plt.figure(figsize=(6, 3.5))
            plt.plot(t, 1000 * rtt, "o", ms=3)
            plt.axvline(60, color="red", ls="--", label="gw shuts down")
            plt.xlim(0, 100)
            plt.xlabel("time [s]")
            plt.ylabel("ping RTT [ms]")
            plt.title("Q2_Gateway: ping node[0] -> lanHost[0] (seed 0)")
            plt.legend()
            plt.grid(True, alpha=0.3)
            plt.tight_layout()
            plt.savefig(os.path.join(PLOTS, "q2_gateway_ping.png"), dpi=150)
            plt.close()
    sent = [r.get("Q2_Gateway.node[0].app[0]", "pingTxSeq:count") for r in runs]
    rows.append(("pings sent (20 s – 100 s)", fmt(*ci95(sent)[:2], 1)))
    rows.append(("replies before t = 60 s (40 pings sent)", fmt(*ci95(before)[:2], 1)))
    rows.append(("replies after t = 60 s", fmt(*ci95(after)[:2], 1)))
    rows.append(("RTT before shutdown [ms]", fmt(*ci95(rtts)[:2])))
    table("Q2_Gateway – ping node[0] → lanHost[0]", ["quantity", "value (mean ± 95% CI)"], rows)


def q2_asymmetric():
    runs = load("Q2_Asymmetric")
    rows = []
    for asym in ("false", "true"):
        rs = [r for r in runs if r.itervars.get("asym") == asym]
        q01 = [r.get("Q2_Asymmetric.node[0].batman", "localTqMean 10.0.0.2") for r in rs]
        q10 = [r.get("Q2_Asymmetric.node[1].batman", "localTqMean 10.0.0.1") for r in rs]
        path_direct = [r.get("Q2_Asymmetric.node[0].batman", "avgTq 10.0.0.2 via 10.0.0.2") for r in rs]
        path_relay = [r.get("Q2_Asymmetric.node[0].batman", "avgTq 10.0.0.2 via 10.0.0.3") for r in rs]
        nh = [r.get("Q2_Asymmetric.node[0].batman", "route 10.0.0.2 nextHop lastOctet") for r in rs]
        via = {"10.0.0.2": 0, "10.0.0.3": 0}
        for x in nh:
            if not math.isnan(x):
                via[f"10.0.0.{int(x)}"] = via.get(f"10.0.0.{int(x)}", 0) + 1
        sent = [r.get("Q2_Asymmetric.node[0].app[0]", "packetSent:count") for r in rs]
        recv = [r.get("Q2_Asymmetric.node[1].app[0]", "packetReceived:count") for r in rs]
        pdr = [b / a for a, b in zip(sent, recv)]
        rows.append((asym, fmt(*ci95(q01)[:2], 1), fmt(*ci95(q10)[:2], 1), fmt(*ci95(path_direct)[:2], 1),
                     fmt(*ci95(path_relay)[:2], 1),
                     f"direct: {via['10.0.0.2']}, via node[2]: {via['10.0.0.3']}", fmt(*ci95(pdr)[:2], 3)))
    table("Q2_Asymmetric – link quality and route node[0] → node[1] (10 seeds each)",
          ["useAsymmetricPenalty", "TQ_local node[0]→node[1]", "TQ_local node[1]→node[0]",
           "path TQ at node[0] via direct link", "path TQ at node[0] via node[2]", "route of node[0] (runs)", "PDR"],
          rows)


# --------------------------------------------------------------------------
# Q3
# --------------------------------------------------------------------------
def q3_metrics(r):
    sent = sum(v for m, v in r.find(".app[0]", "packetSent:count"))
    recv = sum(v for m, v in r.find(".app[0]", "packetReceived:count"))
    delays = [(r.get(m, "endToEndDelay:histogram:mean"), r.get(m, "endToEndDelay:histogram:count"))
              for m, v in r.find(".app[0]", "packetReceived:count")]
    dsum = sum(d * c for d, c in delays if c and not math.isnan(d))
    dcnt = sum(c for d, c in delays if c and not math.isnan(d))
    ctrl = r.get("Q3_MeshStats.overheadMeter", "routingControlBytes:sum", 0.0)
    data_bytes = sum(v for m, v in r.find(".app[0]", "packetReceived:sum(packetBytes)"))
    return {
        "PDR": recv / sent if sent else float("nan"),
        "delay [ms]": 1000 * dsum / dcnt if dcnt else float("nan"),
        "overhead [kB/s]": ctrl / Q3_DURATION / 1000,
        "normalized overhead": ctrl / data_bytes if data_bytes else float("nan"),
        "route changes / node / min": r.get("Q3_MeshStats.routeMeter", "routeChangesPerNodePerMin"),
    }


METRICS = ["PDR", "delay [ms]", "overhead [kB/s]", "normalized overhead", "route changes / node / min"]


def q3_sweep(config, var, xlabel, fname, extra_runs=None, extra_x=None):
    runs = load(config)
    data = defaultdict(lambda: defaultdict(list))     # metric -> (router, x) -> [values]
    allr = [(r, float(r.itervars[var])) for r in runs]
    if extra_runs:
        allr += [(r, extra_x) for r in extra_runs]
    for r, x in allr:
        router = ROUTER_NAMES.get(r.itervars.get("router", "").strip('"'), "B.A.T.M.A.N.")
        for k, v in q3_metrics(r).items():
            data[k][(router, x)].append(v)
    xs = sorted({x for (_, x) in data["PDR"]})
    routers = [ro for ro in ROUTER_ORDER if any((ro, x) in data["PDR"] for x in xs)]
    rows = []
    for metric in METRICS:
        series = {}
        for ro in routers:
            if metric.startswith("route changes") and ro == "AODV":
                continue
            res = [ci95(data[metric][(ro, x)]) for x in xs]
            series[ro] = (xs, [m for m, h, n in res], [h for m, h, n in res])
            for x, (m, h, n) in zip(xs, res):
                rows.append((metric, ro, x, fmt(m, h, 3 if metric in ("PDR", "normalized overhead") else 2), n))
        safe = metric.split(" [")[0].replace(" / ", "_per_").replace(" ", "_")
        errorbar_plot(f"{fname}_{safe}.png", f"{config}: {metric}", xlabel, metric, series, xticks=xs,
                      logy=metric in ("overhead [kB/s]", "normalized overhead"))
    table(f"{config}", ["metric", "protocol", xlabel, "mean ± 95% CI", "seeds"], rows)
    return data


def busiest_relay():
    """host index (10..29: neither source nor sink) with most forwarded packets in the 30-node Q3_Density runs"""
    runs = [r for r in load("Q3_Density") if r.itervars.get("numHosts") == "30"]
    total = defaultdict(float)
    for r in runs:
        for (m, n), v in r.scalars.items():
            if m.endswith("routeMeter") and n.startswith("numForwarded host["):
                idx = int(n[len("numForwarded host["):-1])
                if idx >= 10:
                    total[idx] += v
    ranking = sorted(total.items(), key=lambda kv: -kv[1])
    table("Q3_Failure – busiest relays in the 30-node baseline (sum of numForwarded over all Q3_Density runs with 30 nodes)",
          ["host", "forwarded packets"], [(f"host[{i}]", int(v)) for i, v in ranking[:5]])
    return ranking[0][0] if ranking else None


FAIL_T = 120.0        # the relay shuts down
MIN_GAP = 0.3         # three packet intervals


def sink_packets(run):
    """{sink module: (send times, arrival times)} of the delivered packets of every flow"""
    vecs = run.vectors(lambda m, n: ".app[0]" in m and n == "endToEndDelay:vector")
    return {m: (t - d, t) for (m, n), (t, d) in vecs.items()}


def recovery_time(sent, arrived):
    """time from the shutdown to the arrival of the first packet that was sent after it.
    Packets sent earlier are ignored: they may already have passed the failed relay."""
    late = arrived[sent >= FAIL_T]
    return late.min() - FAIL_T if len(late) else float("inf")


def q3_failure(config, what, plot, baseline):
    """config: Q3_Failure (one fixed relay) or Q3_FailureBusiest (busiest relay of each run).
    baseline: 30-node Q3_Density runs. They use the same seeds and are identical to the
    failure runs until the shutdown, so they show what each flow does without a failure."""
    runs = load(config)
    base = {(r.itervars["router"], r.rep): r for r in baseline}
    none = (np.array([]), np.array([]))
    flow_rec = defaultdict(list)      # recovery time of every affected flow
    seed_rec = defaultdict(list)      # mean recovery time of the affected flows, one value per seed
    unrecovered, flows, active = defaultdict(int), defaultdict(int), defaultdict(int)
    pdr, pdr_base = defaultdict(list), defaultdict(list)
    details = []
    for r in runs:
        router = ROUTER_NAMES[r.itervars["router"].strip('"')]
        b = base.get((r.itervars["router"], r.rep))
        if b is None:
            print(f"{config}: no Q3_Density baseline for {router} seed {r.rep}, run skipped")
            continue
        pdr[router].append(q3_metrics(r)["PDR"])
        pdr_base[router].append(q3_metrics(b)["PDR"])
        fail_flows, base_flows = sink_packets(r), sink_packets(b)
        this_seed = []
        for i in range(5, 10):        # sinks host[5..9]
            m = f"Q3_MeshStats.host[{i}].app[0]"
            flows[router] += 1
            sent, arrived = fail_flows.get(m, none)
            if not np.any((sent >= FAIL_T - 10) & (sent < FAIL_T)):
                continue              # the flow was not delivering before the shutdown
            active[router] += 1
            t_fail = recovery_time(sent, arrived)
            t_base = recovery_time(*base_flows.get(m, none))
            if math.isinf(t_base) or t_fail - t_base <= MIN_GAP:
                continue              # not interrupted, or the same gap exists without the failure
            details.append((router, r.rep, f"host[{i - 5}] → host[{i}]",
                            "never" if math.isinf(t_fail) else f"{t_fail:.2f}", f"{t_base:.2f}"))
            if math.isinf(t_fail):
                unrecovered[router] += 1
            else:
                flow_rec[router].append(t_fail)
                this_seed.append(t_fail)
        if this_seed:
            seed_rec[router].append(np.mean(this_seed))
    rows = []
    for ro in ROUTER_ORDER:
        m, h, n = ci95(seed_rec[ro])
        rows.append((ro, fmt(m, h), n, len(flow_rec[ro]) + unrecovered[ro], unrecovered[ro], active[ro], flows[ro],
                     fmt(*ci95(pdr[ro])[:2], 3), fmt(*ci95(pdr_base[ro])[:2], 3)))
    table(f"{config} – route recovery time after {what} shuts down at t = 120 s",
          ["protocol", "recovery time [s]", "seeds with a recovered flow", "affected flows", "never recovered",
           "flows delivering before the shutdown", "flows in total", "PDR", "PDR without failure"], rows)
    table(f"{config} – affected flows (recovery time without failure = same seed in Q3_Density)",
          ["protocol", "seed", "flow", "recovery time [s]", "without failure [s]"], details)
    plt.figure(figsize=(6, 4))
    for x, ro in enumerate(ROUTER_ORDER):
        m, h, n = ci95(seed_rec[ro])
        if n:
            plt.bar(x, m, yerr=None if math.isnan(h) else h, capsize=6, color=COLORS[ro], alpha=0.7)
            plt.plot([x] * len(flow_rec[ro]), flow_rec[ro], "k.", ms=5)
    plt.xticks(range(len(ROUTER_ORDER)),
               [f"{ro}\n({len(seed_rec[ro])} seeds)" if seed_rec[ro] else f"{ro}\n(no affected flows)"
                for ro in ROUTER_ORDER])
    plt.xlim(-0.5, len(ROUTER_ORDER) - 0.5)
    plt.ylim(bottom=0)
    plt.ylabel("route recovery time [s]")
    plt.title(f"{config}: recovery time (dots: affected flows)")
    plt.grid(True, axis="y", alpha=0.3)
    plt.tight_layout()
    plt.savefig(os.path.join(PLOTS, plot), dpi=150)
    plt.close()


def q3():
    density = load("Q3_Density")
    q3_sweep("Q3_Density", "numHosts", "number of nodes", "q3_density")
    base30 = [r for r in density if r.itervars.get("numHosts") == "30"]
    if glob.glob(os.path.join(RESULTS, "Q3_Mobility-*.sca")):
        q3_sweep("Q3_Mobility", "maxSpeed", "maximum speed [m/s]", "q3_mobility", extra_runs=base30, extra_x=0.0)
    if glob.glob(os.path.join(RESULTS, "Q3_OgmInterval-*.sca")):
        q3_sweep("Q3_OgmInterval", "ogmInterval", "ogmInterval [s]", "q3_ogminterval")
    print("busiest relay:", busiest_relay())
    if glob.glob(os.path.join(RESULTS, "Q3_Failure-*.sca")):
        q3_failure("Q3_Failure", "host[12]", "q3_failure_recovery.png", base30)
    if glob.glob(os.path.join(RESULTS, "Q3_FailureBusiest-*.sca")):
        q3_failure("Q3_FailureBusiest", "the busiest relay of each run", "q3_failure_busiest_recovery.png", base30)


PARTS = {"q1": [q1_chain, q1_diamond, q1_grid], "q2": [q2_gateway, q2_asymmetric], "q3": [q3]}

if __name__ == "__main__":
    parts = sys.argv[1:] or list(PARTS)
    for p in parts:
        for fn in PARTS[p]:
            fn()
    out = os.path.join(HERE, "tables_" + "_".join(parts) + ".md")
    with open(out, "w", encoding="utf-8") as f:
        f.write("# Results (generated by analyze.py)\n\n" + "\n".join(TABLES))
    print("wrote", out)
