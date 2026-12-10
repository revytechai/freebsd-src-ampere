import io
import json
import unittest

import kitpath

devfind = kitpath.load("devfind")
devwork = kitpath.load("devwork")
devperf = kitpath.load("devperf")
schema_check = kitpath.load("schema_check")

PCICONF = """\
hostb0@pci12:0:0:0:\tclass=0x060000 rev=0x00 hdr=0x00 vendor=0x1def device=0xe100 subvendor=0x0000 subdevice=0x0000
vgapci1@pci13:1:0:0:\tclass=0x030000 rev=0xa1 hdr=0x00 vendor=0x10de device=0x2d04 subvendor=0x1462 subdevice=0x5351
bnxt0@pci2:2:0:0:\tclass=0x020000 rev=0x11 hdr=0x00 vendor=0x14e4 device=0x1752 subvendor=0x144a subdevice=0xe010
bnxt3@pci2:2:0:3:\tclass=0x020000 rev=0x11 hdr=0x00 vendor=0x14e4 device=0x1752 subvendor=0x144a subdevice=0xe010
xhci0@pci4:3:0:0:\tclass=0x0c0330 rev=0x03 hdr=0x00 vendor=0x1912 device=0x0014 subvendor=0x0000 subdevice=0x0000
nvme0@pci4:4:0:0:\tclass=0x010802 rev=0x01 hdr=0x00 vendor=0x15b7 device=0x5045 subvendor=0x15b7 subdevice=0x5045
nvme1@pci4:5:0:0:\tclass=0x010802 rev=0x01 hdr=0x00 vendor=0x15b7 device=0x5045 subvendor=0x15b7 subdevice=0x5045
xhci1@pci5:3:0:0:\tclass=0x0c0330 rev=0x00 hdr=0x00 vendor=0x1b21 device=0x3042 subvendor=0x1b21 subdevice=0x2142
igb0@pci5:1:0:0:\tclass=0x020000 rev=0x03 hdr=0x00 vendor=0x8086 device=0x1533 subvendor=0xffff subdevice=0x0000
none2@pci0:1:0:0:\tclass=0x028000 rev=0x00 hdr=0x00 vendor=0x10ec device=0xb852 subvendor=0x1a3b subdevice=0x5470
"""
MLX = ("mlx5_core0@pci6:0:0:0:\tclass=0x020000 rev=0x00 hdr=0x00 vendor=0x15b3 "
       "device=0x1017 subvendor=0x15b3 subdevice=0x0008\n"
       "    cap 10[60] = PCI-Express 2 endpoint max data 256(256)\n"
       "    ecap 0010[180] = SR-IOV 1 VFs configured out of 8 supported\n"
       "mlx5_core1@pci6:0:0:1:\tclass=0x020000 rev=0x00 hdr=0x00 vendor=0x15b3 "
       "device=0x1017 subvendor=0x15b3 subdevice=0x0008\n"
       "mlx5_vf0@pci6:0:0:2:\tclass=0x020000 rev=0x00 hdr=0x00 vendor=0x15b3 "
       "device=0x1018 subvendor=0x15b3 subdevice=0x0008\n")
CAMCONTROL = """\
scbus0 on nvme0 bus 0:
<WD_BLACK SN7100 2TB 7615M0WD>     at scbus0 target 0 lun 1 (pass0,nda0)
<>                                 at scbus0 target -1 lun ffffffff ()
scbus1 on nvme1 bus 0:
<WD_BLACK SN7100 2TB 7615M0WD>     at scbus1 target 0 lun 1 (pass1,nda1)
scbus-1 on xpt0 bus 0:
<>                                 at scbus-1 target -1 lun ffffffff (xpt0)
"""
DISKINFO_T = """\
/dev/nda0
\t512 \t# sectorsize
Seek times:
\tFull stroke:\t  250 iter in   0.002 sec =    0.008 msec
\tHalf stroke:\t  250 iter in   0.002 sec =    0.009 msec
Transfer rates:
\toutside:       102400 kbytes in   0.059360 sec =  1725 MB/s
\tmiddle:        102400 kbytes in   0.059360 sec =  1700 MB/s
\tinside:        102400 kbytes in   0.059360 sec =  1650000 kbytes/sec
"""
DISKINFO_I = """\
Synchronous random reads:
\t     4 kbytes:     0.1 msec,  9000 iops
\t    64 kbytes:     0.2 msec,  4500 iops
"""
DISKINFO_C = """\
I/O command overhead:
\ttime to read 10MB block      0.010 sec       =    0.000 msec/sector
\tcalculated command overhead                  =    0.003 msec/sector
"""
DD = "2147483648 bytes transferred in 1.000000 secs (2147483648 bytes/sec)\n"
IPERF = json.dumps({"end": {"sum_received": {"bits_per_second": 9.4e9}}})
IFCONFIG = {
    "bnxt3": "\tinet 99.48.162.162 netmask 0xffffff80 broadcast 99.48.162.255\n"
             "\tmedia: Ethernet autoselect (10GBase-KR <full-duplex>)\n"
             "\tstatus: active\n",
    "bnxt0": "\tmedia: Ethernet autoselect\n\tstatus: no carrier\n",
    "igb0": "\tinet 192.168.4.124 netmask 0xfffffc00 broadcast 192.168.7.255\n"
            "\tmedia: Ethernet autoselect (1000baseT <full-duplex>)\n"
            "\tstatus: active\n",
}
INVENTORY = {
    "freedev010.yaml": 'hostname: freedev010\ninterfaces:\n  re0:\n'
                       '    ipv4: 99.48.162.236/25 (DHCP)\ndns: {A: 99.48.162.236,'
                       ' AAAA: "x"}\nbastille_jails:\n  - name: j\n'
                       '    ipv4: "10.0.0.5 "\n',
    "amp001.yaml": 'hostname: "amp001"\ndns: {A: 99.48.162.162}\n',
    "far.yaml": 'hostname: far\ndns: {A: 8.8.8.8}\n',
}


class Fake:
    """Answers for the commands of a host, and remembers each one."""

    def __init__(self, extra=None, fibs="1\n", peer_ok=True):
        self.calls = []
        self.fibs = fibs
        self.peer_ok = peer_ok
        self.pciconf = PCICONF
        self.extra = extra or {}

    def __call__(self, cmd):
        self.calls.append(list(cmd))
        name = cmd[0]
        if name == "pciconf":
            return 0, self.pciconf
        if name == "camcontrol":
            return 0, CAMCONTROL
        if name == "ifconfig":
            return self.ifconfig(cmd)
        if name == "sysctl":
            return self.sysctl(cmd[-1])
        if name == "diskinfo":
            return 0, {"-t": DISKINFO_T, "-i": DISKINFO_I,
                       "-c": DISKINFO_C}[cmd[1]]
        if name == "dd":
            return 0, DD
        if name == "ssh":
            return (0, "") if self.peer_ok else (255, "no route")
        if name in ("iperf3", "setfib"):
            return 0, IPERF
        if name == "usbconfig" and cmd[1] == "list":
            return 0, ("ugen0.1: <hub> at usbus0, cfg=0\n"
                       "ugen1.1: <hub> at usbus1, cfg=0\n")
        if name == "usbconfig":
            return 0, "ugen0.1: <hub>\nugen0.2: <kbd>\n"
        if name == "which":
            return 0, "/usr/local/bin/iperf3"
        return 0, ""

    def ifconfig(self, cmd):
        if cmd[1] == "-l":
            return 0, "igb0 lo0 bnxt0 bnxt3\n"
        return 0, IFCONFIG.get(cmd[1], "")

    def sysctl(self, oid):
        if oid == "net.fibs":
            return 0, self.fibs
        locations = {"dev.bnxt.0.%location": "dbsf=pci2:2:0:0",
                     "dev.bnxt.3.%location": "dbsf=pci2:2:0:3",
                     "dev.igb.0.%location": "dbsf=pci5:1:0:0"}
        if oid in locations:
            return 0, "slot=0 function=0 " + locations[oid] + "\n"
        if oid == "dev.usbus.0.%parent":
            return 0, "xhci0\n"
        if oid == "dev.usbus.1.%parent":
            return 0, "xhci1\n"
        return 1, "unknown oid"


def doc_of(argv, fake):
    out = io.StringIO()
    rc = devperf.main(argv + ["--json"], fake, out)
    return rc, json.loads(out.getvalue())


def by_selector(doc, text):
    return [d for d in doc["devices"]
            if devfind.selector_text(d["selector"]) == text][0]


class FindTest(unittest.TestCase):
    def test_every_device_is_found_with_its_kind(self):
        devs = devfind.parse_pciconf(PCICONF)
        kinds = {}
        for d in devs:
            kinds.setdefault(d["kind"], []).append(d["driver"] + str(d["unit"]))
        self.assertEqual(sorted(kinds["nvme"]), ["nvme0", "nvme1"])
        self.assertEqual(sorted(kinds["network"]),
                         ["bnxt0", "bnxt3", "igb0", "none2"])
        self.assertEqual(sorted(kinds["usb"]), ["xhci0", "xhci1"])
        self.assertEqual(kinds["gpu"], ["vgapci1"])

    def test_a_driver_with_an_underscore_and_the_sriov_counts(self):
        devs = devfind.parse_pciconf(MLX)
        self.assertEqual([(d["driver"], d["unit"]) for d in devs],
                         [("mlx5_core", 0), ("mlx5_core", 1), ("mlx5_vf", 0)])
        self.assertEqual((devs[0]["vfs_configured"], devs[0]["vfs_supported"]),
                         (1, 8))
        self.assertEqual(devs[2]["selector"]["function"], 2)

    def test_the_namespaces_of_each_controller(self):
        self.assertEqual(devfind.nvme_namespaces(Fake()),
                         {"nvme0": ["nda0"], "nvme1": ["nda1"]})

    def test_the_interface_behind_a_function(self):
        self.assertEqual(devfind.interfaces(Fake())["pci2:2:0:3"], ["bnxt3"])

    def test_a_child_device_finds_its_function_through_its_parent(self):
        calls = {"dev.mce.0.%location": (1, ""),
                 "dev.mce.0.%parent": (0, "mlx5_core0\n"),
                 "dev.mlx5_core.0.%location": (0, "dbsf=pci6:0:0:0\n")}

        def execute(cmd):
            return calls.get(cmd[-1], (1, ""))
        self.assertEqual(devfind.location_of(execute, "mce", 0),
                         {"domain": 6, "bus": 0, "slot": 0, "function": 0})

    def test_peers_are_the_inventory_hosts_on_the_link_but_not_ourselves(self):
        hosts = devfind.inventory_hosts(lambda n: INVENTORY[n], sorted(INVENTORY))
        names = [h for h, _ in hosts]
        self.assertIn("freedev010", names)
        link = {"address": "99.48.162.162", "prefix": 25}
        self.assertEqual(devfind.peers_on(link, hosts, ["99.48.162.162"]),
                         ["freedev010"])
        igb = {"address": "192.168.4.124", "prefix": 22}
        self.assertEqual(devfind.peers_on(igb, hosts, ["192.168.4.124"]), [])

    def test_the_jail_addresses_of_a_host_are_not_the_host(self):
        hosts = devfind.inventory_hosts(lambda n: INVENTORY[n], ["freedev010.yaml"])
        self.assertEqual(hosts[0][1], ["99.48.162.236"])


class ParseTest(unittest.TestCase):
    def test_diskinfo_t(self):
        got = devwork.parse_diskinfo_t(DISKINFO_T)
        self.assertEqual(got["transfer_outside"], 1725)
        self.assertEqual(got["transfer_inside"], 1650)
        self.assertEqual(got["seek_full_stroke"], 0.008)

    def test_diskinfo_i_and_c_and_dd(self):
        self.assertEqual(devwork.parse_diskinfo_i(DISKINFO_I)["iops_4_kbytes"],
                         9000)
        self.assertEqual(devwork.parse_diskinfo_c(DISKINFO_C),
                         {"command_overhead": 0.003})
        self.assertEqual(devwork.parse_dd(DD), {"read": 2048.0})
        self.assertEqual(devwork.parse_dd("nonsense"), {})

    def test_iperf(self):
        self.assertAlmostEqual(devwork.parse_iperf(IPERF), 9.4)
        self.assertIsNone(devwork.parse_iperf("not json"))
        self.assertIsNone(devwork.parse_iperf("{}"))


class PlanTest(unittest.TestCase):
    def plan(self, **kw):
        fake = Fake(**kw)
        rc, doc = doc_of(["--plan", "--inventory", "/nonexistent"], fake)
        self.assertEqual(rc, 0)
        return fake, doc

    def test_every_nvme_namespace_and_every_other_device_is_planned(self):
        fake, doc = self.plan()
        self.assertEqual(doc["mode"], "plan")
        for sel, disk in (("pci4:4:0:0", "nda0"), ("pci4:5:0:0", "nda1")):
            self.assertIn("/dev/" + disk, by_selector(doc, sel)["workloads"][0])
        self.assertTrue(by_selector(doc, "pci4:3:0:0")["workloads"])
        self.assertTrue(by_selector(doc, "pci13:1:0:0")["notes"])

    def test_the_plan_runs_no_workload(self):
        fake, _ = self.plan()
        names = {c[0] for c in fake.calls}
        self.assertFalse(names & {"diskinfo", "dd", "iperf3", "setfib", "ssh"})
        for c in fake.calls:
            if c[0] == "usbconfig":
                self.assertEqual(c, ["usbconfig", "list"])

    def test_a_down_link_and_a_link_with_no_peer_are_not_measured(self):
        fake, doc = self.plan()
        nics = {k: v for d in doc["devices"]
                for k, v in d["facts"].get("interfaces", {}).items()}
        self.assertEqual(nics["bnxt0"]["status"], "no carrier")
        self.assertEqual(nics["igb0"]["peers"], [])

    def test_a_nic_that_appears_is_planned_without_a_code_change(self):
        fake = Fake()
        fake.pciconf = PCICONF + MLX
        rc, doc = doc_of(["--plan", "--inventory", "/nonexistent"], fake)
        mlx = [d for d in doc["devices"] if d["driver"].startswith("mlx5")]
        self.assertEqual(len(mlx), 3)
        self.assertEqual(by_selector(doc, "pci6:0:0:0")["vfs_configured"], 1)
        self.assertTrue(any(d["selector"]["function"] == 2 for d in mlx))

    def test_each_usb_bus_belongs_to_its_own_controller(self):
        _, doc = self.plan()
        self.assertEqual(by_selector(doc, "pci4:3:0:0")["facts"]["buses"], [0])
        self.assertEqual(by_selector(doc, "pci5:3:0:0")["facts"]["buses"], [1])

    def test_the_text_plan_prints(self):
        out = io.StringIO()
        devperf.main(["--plan", "--inventory", "/nonexistent"], Fake(), out)
        self.assertIn("nvme", out.getvalue())
        self.assertIn("/dev/nda0", out.getvalue())

    def test_a_wrong_option_is_refused(self):
        for argv in ([], ["--run", "--runs", "0"], ["--plan", "--bogus"],
                     ["--run", "--runs"]):
            self.assertEqual(devperf.main(argv, Fake(), io.StringIO()), 2, argv)


CONSOLE_COMMAND = ["sh", "-c", "seq 1 20000 > /dev/ttyv0"]


class ConsoleFake(Fake):
    """A host whose console is the vt driver on /dev/ttyv0."""
    def __init__(self, vty="vt\n", **kw):
        super().__init__(**kw)
        self.vty = vty

    def sysctl(self, oid):
        if oid == "kern.vty":
            return (0, self.vty) if self.vty is not None else (1, "unknown")
        return super().sysctl(oid)


class Clock:
    """A clock that moves a fixed step each time it is read."""
    def __init__(self, step):
        self.now = 0.0
        self.step = step

    def __call__(self):
        self.now += self.step
        return self.now


def console_doc(fake, clock=None, exists=lambda path: True, mode="--run"):
    out = io.StringIO()
    argv = [mode, "--runs", "3", "--inventory", "/nonexistent", "--json"]
    devperf.main(argv, fake, out, clock=clock or Clock(2.0), exists=exists)
    return json.loads(out.getvalue())


class ConsoleTest(unittest.TestCase):
    def measure(self, doc):
        return {m["id"]: m for m in doc["console"]["measures"]}

    def test_the_scroll_rate_is_lines_per_second_over_three_runs(self):
        fake = ConsoleFake()
        doc = console_doc(fake, Clock(1.0))
        m = self.measure(doc)["console.scroll_lines_per_s"]
        self.assertTrue(m["available"])
        self.assertEqual(m["unit"], "lines/s")
        self.assertEqual(m["direction"], "higher_is_better")
        # each run is read at its start and its end, one second apart
        self.assertEqual(m["values"], [20000.0] * 3)
        self.assertEqual(sum(1 for c in fake.calls if c == CONSOLE_COMMAND), 3)

    def test_a_serial_console_is_not_measured_and_says_why(self):
        for vty in ("sc\n", None):
            fake = ConsoleFake(vty=vty)
            doc = console_doc(fake)
            m = self.measure(doc)["console.scroll_lines_per_s"]
            self.assertFalse(m["available"])
            self.assertIn("kern.vty", m["reason"])
            self.assertNotIn(CONSOLE_COMMAND, fake.calls)

    def test_a_missing_console_device_is_not_measured_and_says_why(self):
        fake = ConsoleFake()
        doc = console_doc(fake, exists=lambda path: False)
        m = self.measure(doc)["console.scroll_lines_per_s"]
        self.assertFalse(m["available"])
        self.assertIn("/dev/ttyv0", m["reason"])
        self.assertNotIn(CONSOLE_COMMAND, fake.calls)

    def test_the_plan_writes_nothing_to_the_console(self):
        fake = ConsoleFake()
        doc = console_doc(fake, mode="--plan")
        self.assertNotIn(CONSOLE_COMMAND, fake.calls)
        self.assertTrue(any("ttyv0" in w for w in doc["console"]["workloads"]))
        self.assertEqual(doc["console"]["measures"], [])

    def test_a_clock_that_did_not_advance_is_no_value(self):
        doc = console_doc(ConsoleFake(), Clock(0.0))
        m = self.measure(doc)["console.scroll_lines_per_s"]
        self.assertFalse(m["available"])

    def test_the_parser_of_the_rate(self):
        self.assertEqual(devwork.scroll_rate(20000, 2.0), 10000.0)
        self.assertIsNone(devwork.scroll_rate(20000, 0.0))
        self.assertIsNone(devwork.scroll_rate(20000, -1.0))

    def test_the_document_with_a_console_validates_against_its_schema(self):
        import os
        doc = console_doc(ConsoleFake())
        with open(os.path.join(kitpath.SCHEMA_DIR,
                               "pciebench.devperf.schema.json")) as f:
            schema = json.load(f)
        self.assertEqual(schema_check.errors(schema, doc, schema, "$"), [])


class NoWriteTest(unittest.TestCase):
    """Every command of a full run reads, and the one that writes is named."""
    ALLOWED = {"pciconf", "camcontrol", "ifconfig", "sysctl", "diskinfo", "dd",
               "ssh", "iperf3", "setfib", "usbconfig", "which", "sh"}

    def test_no_command_writes_to_a_device(self):
        fake = ConsoleFake()
        console_doc(fake)
        for cmd in fake.calls:
            self.assertIn(cmd[0], self.ALLOWED, cmd)
            text = " ".join(cmd)
            if cmd[0] == "dd":
                # a disk is only read: its data goes to /dev/null
                self.assertIn("of=/dev/null", cmd)
            elif cmd[0] == "sh":
                # The one command that writes: it is a write to the console,
                # not to a device register.
                self.assertEqual(cmd, CONSOLE_COMMAND)
            else:
                self.assertNotIn(">", text)
            if cmd[0] == "diskinfo":
                self.assertNotIn("-w", cmd)


class SwappedNames(Fake):
    """The same host after a reboot in which the disks were numbered the other
    way round: the controller at pci4:4:0:0 now has nda1."""
    def __call__(self, cmd):
        if cmd[0] == "camcontrol":
            return 0, CAMCONTROL.replace("nda0", "ndaX").replace(
                "nda1", "nda0").replace("ndaX", "nda1")
        return super().__call__(cmd)


class DiskKeyTest(unittest.TestCase):
    """A disk is found again by its controller and its namespace, never by the
    name that the kernel gave it at this boot."""
    def ids(self, fake):
        rc, doc = doc_of(["--run", "--runs", "2", "--inventory",
                          "/nonexistent"], fake)
        return {devfind.selector_text(d["selector"]):
                sorted(m["id"] for m in d["measures"])
                for d in doc["devices"] if d["kind"] == "nvme"}, doc

    def test_the_measure_ids_do_not_depend_on_the_names_of_the_disks(self):
        first, _ = self.ids(Fake())
        second, doc = self.ids(SwappedNames())
        self.assertEqual(first, second)
        for ids in first.values():
            self.assertTrue(ids)
            self.assertTrue(all(i.startswith("nvme.ns1.") for i in ids), ids)
        # the name is still said, as a fact of the boot
        nvme = by_selector(doc, "pci4:4:0:0")
        self.assertEqual(nvme["facts"]["namespaces"], ["nda1"])
        self.assertEqual(nvme["facts"]["namespace_ids"], {"nda1": 1})

    def test_the_namespace_ids_come_from_the_lun(self):
        text = CAMCONTROL.replace("lun 1 (pass1", "lun 3 (pass1")
        self.assertEqual(devfind.nvme_namespace_ids(
            lambda cmd: (0, text)), {"nda0": 1, "nda1": 3})


class RunTest(unittest.TestCase):
    def run_doc(self, fake=None, inventory="/nonexistent"):
        fake = fake or Fake()
        rc, doc = doc_of(["--run", "--runs", "3", "--inventory", inventory],
                         fake)
        return fake, doc

    def test_the_disks_are_measured_and_only_ever_read(self):
        fake, doc = self.run_doc()
        ids = [m["id"] for m in by_selector(doc, "pci4:4:0:0")["measures"]]
        self.assertIn("nvme.ns1.sequential_read", ids)
        self.assertIn("nvme.ns1.transfer_outside", ids)
        self.assertIn("nvme.ns1.iops_4_kbytes", ids)
        self.assertIn("nvme.ns1.command_overhead", ids)
        for cmd in fake.calls:
            if cmd[0] == "diskinfo":
                self.assertNotIn("-w", cmd)
            if cmd[0] == "dd":
                self.assertIn("of=/dev/null", cmd)
                self.assertTrue(cmd[1].startswith("if=/dev/nda"))
        m = [x for x in by_selector(doc, "pci4:4:0:0")["measures"]
             if x["id"] == "nvme.ns1.sequential_read"][0]
        self.assertEqual(len(m["values"]), 3)

    def test_the_usb_bus_is_counted_and_timed(self):
        _, doc = self.run_doc()
        ms = {m["id"]: m for m in by_selector(doc, "pci4:3:0:0")["measures"]}
        self.assertEqual(ms["usb.usbus0.device_count"]["median"], 2)
        self.assertIn("usb.usbus0.enumerate_time", ms)

    def test_without_a_peer_the_throughput_is_not_measured_not_looped_back(self):
        fake, doc = self.run_doc()
        nic = by_selector(doc, "pci2:2:0:3")["measures"]
        self.assertTrue(all(not m["available"] for m in nic))
        self.assertIn("no host of the inventory", nic[0]["reason"])
        self.assertNotIn("iperf3", {c[0] for c in fake.calls})

    def test_with_a_peer_on_the_link_it_is_measured_over_ssh(self):
        import tempfile, os
        with tempfile.TemporaryDirectory() as inv:
            for name, text in INVENTORY.items():
                with open(os.path.join(inv, name), "w") as f:
                    f.write(text)
            fake, doc = self.run_doc(inventory=inv)
        nic = by_selector(doc, "pci2:2:0:3")
        self.assertEqual(nic["measures"][0]["median"], 9.4)
        self.assertIn("freedev010", nic["notes"][0])
        self.assertTrue(any(c[0] == "ssh" and "freedev010" in c
                            for c in fake.calls))
        igb = by_selector(doc, "pci5:1:0:0")["measures"]
        self.assertFalse(igb[0]["available"])

    def test_a_peer_that_cannot_be_reached_is_not_measured(self):
        import tempfile, os
        with tempfile.TemporaryDirectory() as inv:
            for name, text in INVENTORY.items():
                with open(os.path.join(inv, name), "w") as f:
                    f.write(text)
            fake, doc = self.run_doc(Fake(peer_ok=False), inventory=inv)
        nic = by_selector(doc, "pci2:2:0:3")["measures"]
        self.assertFalse(nic[0]["available"])
        self.assertIn("freedev010", nic[0]["reason"])

    def test_two_cabled_ports_are_tested_against_each_other(self):
        fake = Fake(fibs="3\n")
        quiet = {"status: active": "status: active"}
        fake.pciconf = PCICONF + (
            "bnxt1@pci2:2:0:1:\tclass=0x020000 rev=0x11 hdr=0x00 vendor=0x14e4 "
            "device=0x1752 subvendor=0x144a subdevice=0xe010\n")
        loc = fake.sysctl
        fake.sysctl = lambda oid: (0, "dbsf=pci2:2:0:1") if oid == \
            "dev.bnxt.1.%location" else loc(oid)
        fake.ifconfig = lambda cmd: (0, "igb0 bnxt0 bnxt1 bnxt3\n") \
            if cmd[1] == "-l" else (0, "\tstatus: active\n" if cmd[1] in
                                    ("bnxt0", "bnxt1") else IFCONFIG[cmd[1]])
        self.assertTrue(quiet)
        _, doc = self.run_doc(fake)
        self.assertEqual(doc["pairs"], [{"ports": ["bnxt0", "bnxt1"]}])
        names = [c for c in fake.calls if c[0] == "setfib"]
        self.assertTrue(names)
        setup = [i for i, c in enumerate(fake.calls) if c[:3] ==
                 ["ifconfig", "bnxt0", "fib"]]
        self.assertEqual(fake.calls[setup[0]][3], "1")
        self.assertEqual(fake.calls[setup[-1]][3], "0")
        measures = by_selector(doc, "pci2:2:0:0")["measures"]
        self.assertTrue(any(m["id"] == "network.bnxt0.bnxt1.pair_tcp"
                            and m["available"] for m in measures))

    def test_a_pair_needs_enough_fibs(self):
        measures, note = devwork.pair_run(Fake(fibs="1\n"), "a0", "a1", 2)
        self.assertFalse(measures[0]["available"])
        self.assertIn("net.fibs is 1", note)

    def test_iperf3_is_installed_only_when_a_link_has_a_peer_to_measure_against(self):
        import tempfile, os
        _, doc = self.run_doc()
        self.assertEqual(devperf.install_missing(
            Fake(), doc["devices"]), "present")
        calls = []

        def execute(cmd):
            calls.append(cmd)
            return (1, "") if cmd[0] == "which" else (0, "")
        devperf.install_missing(execute, doc["devices"])
        self.assertNotIn(["pkg", "install", "-y", "iperf3"], calls)
        with tempfile.TemporaryDirectory() as inv:
            for name, text in INVENTORY.items():
                with open(os.path.join(inv, name), "w") as f:
                    f.write(text)
            _, doc = self.run_doc(inventory=inv)
        calls.clear()
        devperf.install_missing(execute, doc["devices"])
        self.assertIn(["pkg", "install", "-y", "iperf3"], calls)

    def test_the_document_validates_against_its_schema(self):
        _, doc = self.run_doc()
        import os
        with open(os.path.join(kitpath.SCHEMA_DIR,
                               "pciebench.devperf.schema.json")) as f:
            schema = json.load(f)
        self.assertEqual(schema_check.errors(schema, doc, schema, "$"), [])
        doc["mode"] = "walk"
        self.assertNotEqual(schema_check.errors(schema, doc, schema, "$"), [])


if __name__ == "__main__":
    unittest.main()
