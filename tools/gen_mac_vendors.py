#!/usr/bin/env python3
"""Writes src/core/mac_makers.h: who made a network card, by the first three bytes of its address.

Usage: curl -O https://standards-oui.ieee.org/oui/oui.csv
       python3 tools/gen_mac_vendors.py oui.csv > src/core/mac_makers.h
Not the whole list (40000 entries, mostly telephones and televisions): who makes what stands on a developer's bench, and the
computers, switches and printers it is to be told from.
"""
import csv
import re
import sys

MAKERS = [  # name as shown, makes boards and devices for the bench, its names in the list
    # chips and modules: the address of a board is usually that of its chip
    ("STMicroelectronics", True, r"stmicroelectr|stmicrolectr"), ("Espressif", True, r"^espressif"), ("Raspberry Pi", True, r"^raspberry pi"),
    ("Microchip", True, r"^microchip tech|^atmel corp|^standard microsystems|^micrel"), ("WIZnet", True, r"^wiznet"), ("Texas Instruments", True, r"^texas instruments"),
    ("NXP", True, r"^nxp\b|^freescale"), ("Arduino", True, r"^arduino"), ("Nordic Semiconductor", True, r"^nordic semi"), ("Silicon Labs", True, r"^silicon laboratories"),
    ("Renesas", True, r"^renesas"), ("Infineon", True, r"^infineon"), ("Analog Devices", True, r"^analog devices"), ("Xilinx", True, r"^xilinx"), ("GigaDevice", True, r"^gigadevice"),
    ("WCH", True, r"qinheng"), ("Bouffalo Lab", True, r"bouffalo"), ("Allwinner", True, r"^allwinner"), ("Amlogic", True, r"^amlogic"), ("NVIDIA", True, r"^nvidia"),
    ("DAVICOM", True, r"^davicom"), ("u-blox", True, r"^u-blox"), ("Quectel", True, r"^quectel"), ("Telit", True, r"^telit\b"), ("Sierra Wireless", True, r"^sierra wireless"),
    # boards and embedded computers
    ("Toradex", True, r"^toradex"), ("PHYTEC", True, r"^phytec"), ("Variscite", True, r"^variscite"), ("TechNexion", True, r"^technexion"), ("SolidRun", True, r"^solidrun"),
    ("CompuLab", True, r"^compulab"), ("Gateworks", True, r"^gateworks"), ("Boundary Devices", True, r"^boundary devices"), ("Engicam", True, r"^engicam"),
    ("Embedded Artists", True, r"^embedded artists"), ("Kontron", True, r"^kontron"), ("congatec", True, r"^congatec"), ("AAEON", True, r"^aaeon"), ("Advantech", True, r"^advantech"),
    ("ICP DAS", True, r"^icpdas"), ("Seeed", True, r"^seeed"), ("Adafruit", True, r"^adafruit"), ("Lantronix", True, r"^lantronix"), ("Moxa", True, r"^moxa"), ("Perle", True, r"^perle"),
    # tools and measuring devices
    ("SEGGER", True, r"^segger"), ("Lauterbach", True, r"^lauterbach"), ("PEAK-System", True, r"^peak-system"), ("Vector", True, r"^vector informatik"), ("Kvaser", True, r"^kvaser"),
    ("HMS Networks", True, r"^hms industrial"), ("National Instruments", True, r"^national instruments"), ("Keysight", True, r"^keysight"), ("Agilent", True, r"^agilent"),
    ("Tektronix", True, r"tektronix"), ("Rohde & Schwarz", True, r"^rohde"), ("RIGOL", True, r"^rigol"), ("SIGLENT", True, r"siglent"), ("Fluke", True, r"fluke"),
    # machines
    ("Siemens", True, r"^siemens (?!home|canada)"), ("Beckhoff", True, r"^beckhoff"), ("B&R", True, r"^b&r ind"), ("Phoenix Contact", True, r"^phoenix contact"), ("WAGO", True, r"^wago"),
    ("Hilscher", True, r"^hilscher"), ("Schneider Electric", True, r"^schneider electric"), ("Rockwell Automation", True, r"^rockwell automation"), ("OMRON", True, r"^omron (?!health)"),
    ("Mitsubishi Electric", True, r"^mitsubishi electric"), ("KEYENCE", True, r"^keyence"), ("Cognex", True, r"^cognex"), ("Basler", True, r"^basler ag"), ("Festo", True, r"^festo"),
    ("SICK", True, r"^sick ag"), ("Balluff", True, r"^balluff"), ("TURCK", True, r"^turck"), ("ifm", True, r"^ifm elec"), ("Pepperl+Fuchs", True, r"^pepperl"),
    ("Weidmüller", True, r"^weidm"), ("Murrelektronik", True, r"^murrelek"), ("Delta Electronics", True, r"^delta electronics"), ("Inovance", True, r"inovance"), ("FATEK", True, r"^fatek"),
    ("ABB", True, r"^abb\b"), ("Honeywell", True, r"^honeywell"), ("Emerson", True, r"^emerson"), ("Bosch", True, r"^(robert )?bosch"), ("Lenze", True, r"^lenze"), ("SEW", True, r"^sew eurodrive"),
    ("Danfoss", True, r"^danfoss"), ("Eaton", True, r"^eaton"), ("FANUC", True, r"^fanuc"), ("KUKA", True, r"^kuka"), ("Yaskawa", True, r"^yaskawa"), ("Parker", True, r"^parker"),
    ("Red Lion", True, r"^red lion"), ("Hirschmann", True, r"hirschmann"), ("Westermo", True, r"^westermo"), ("Softing", True, r"^softing"),
    ("Trimble", True, r"trimble"), ("Garmin", True, r"^garmin"), ("NovAtel", True, r"^novatel inc"), ("Aselsan", True, r"^aselsan"),
    # what else is in a network
    ("TP-Link", False, r"^tp-link"), ("Cisco", False, r"^cisco"), ("Ubiquiti", False, r"^ubiquiti"), ("MikroTik", False, r"^routerboard"), ("Zyxel", False, r"^zyxel"), ("D-Link", False, r"^d-link"),
    ("NETGEAR", False, r"^netgear"), ("Tenda", False, r"tenda tech"), ("Juniper", False, r"^juniper net"), ("HP", False, r"^hewlett packard|^hp inc"), ("Dell", False, r"^dell\b"), ("Lenovo", False, r"^lenovo"),
    ("ASUS", False, r"^asustek"), ("ASRock", False, r"^asrock"), ("Gigabyte", False, r"^giga-byte"), ("MSI", False, r"^micro-star"), ("Supermicro", False, r"^super micro"),
    ("Fujitsu", False, r"^fujitsu"), ("Toshiba", False, r"^toshiba"), ("Intel", False, r"^intel corp"), ("Realtek", False, r"^realtek"), ("ASIX", False, r"^asix"), ("Broadcom", False, r"^broadcom"),
    ("Foxconn", False, r"^hon hai|^foxconn"), ("Pegatron", False, r"^pegatron"), ("Quanta", False, r"^quanta computer"), ("Compal", False, r"^compal"), ("Wistron", False, r"^wistron"),
    ("Liteon", False, r"^liteon"), ("AzureWave", False, r"^azurewave"), ("VMware", False, r"^vmware"), ("VirtualBox", False, r"^pcs systemtechnik"), ("Hyper-V", False, r"^microsoft corp"),
    ("Synology", False, r"^synology"), ("QNAP", False, r"^qnap"), ("Brother", False, r"^brother ind"), ("Canon", False, r"^canon"), ("Epson", False, r"^seiko epson"),
    ("Hikvision", False, r"hikvision"), ("Dahua", False, r"dahua tech"), ("Axis", False, r"^axis comm"),
]


def main():
    patterns = [re.compile(p, re.IGNORECASE) for _, _, p in MAKERS]
    found, count = [], [0] * len(MAKERS)
    with open(sys.argv[1], encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if row["Registry"] != "MA-L":
                continue
            name = re.sub(r"\s+", " ", row["Organization Name"]).strip()
            for i, p in enumerate(patterns):
                if p.search(name):
                    found.append((int(row["Assignment"], 16), i))
                    count[i] += 1
                    break
    for (name, _, _), n in zip(MAKERS, count):
        if not n:
            sys.exit(f"{name}: not in the list any more")
    found.sort()
    print("#pragma once\n\n// Generated by tools/gen_mac_vendors.py from the list of the IEEE (https://standards-oui.ieee.org/oui/oui.csv): do not edit.\n")
    print("#include <cstdint>\n\nnamespace kamil::mac_makers {\n")
    print("struct Maker {\n    const wchar_t* name;\n    bool board;\n};\n\ninline constexpr Maker kMakers[] = {")
    for name, board, _ in MAKERS:
        print(f'    {{L"{name}", {"true" if board else "false"}}},')
    print("};\n\n// The first three bytes of an address, then the index of its maker: in order.\ninline constexpr uint32_t kPrefixes[] = {")
    cells = [f"0x{prefix:06X}{maker:02X}" for prefix, maker in found]
    for i in range(0, len(cells), 12):
        print("    " + ", ".join(cells[i:i + 12]) + ",")
    print("};\n\n}  // namespace kamil::mac_makers")
    print(f"{len(found)} prefixes of {len(MAKERS)} makers", file=sys.stderr)


main()
