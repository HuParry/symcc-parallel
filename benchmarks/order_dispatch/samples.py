#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate deterministic starting orders and, optionally, bug trigger inputs."""

import argparse
import struct
from pathlib import Path

HEADER = "<BBBBBBBBHHHBBBBHIBBBBBBBBBBBB"
# service, flags1, flags2, destZone, originZone, memberTier, timeSlot, payment,
# budget, weightLimit, volumeLimit,
# itemCount, couponIndex, addressTier, routeHints,
# deadlineMinutes, customerHash, loyaltyPoints, creditScore, priorReturns, promoFlags,
# courierPrefs, vehicleType, installments, hazardClass, customsRegion,
# insuranceLevel, deliveryWindow, routeMode

ITEM = "<BBHBBBBBBBB"
# category, quantity-1, unitPrice, unitWeight, flags, originWarehouse,
# shelfLife, dimLength, dimWidth, dimHeight, handlingCode


def header(service=0, flags1=0, flags2=0, dest=3, origin=3, tier=2, slot=8,
           payment=0, budget=5000, weight=5000, volume=3000, count=2,
           coupon=0, addr=0, hints=0, deadline=1440, chash=0x12345678,
           loyalty=0, credit=80, returns=0, promo=0,
           courier=0, vehicle=0, install=1, hazard=0, customs=0,
           insurance=0, window=0, route_mode=0):
    return struct.pack(
        HEADER,
        service, flags1, flags2, dest, origin, tier, slot, payment,
        budget, weight, volume, count, coupon, addr, hints,
        deadline, chash, loyalty, credit, returns, promo,
        courier, vehicle, install, hazard, customs, insurance, window, route_mode,
    ) + b"\x00" * 12


def item(category=0, quantity=1, price=50, weight=3, flags=0, warehouse=3,
         shelf=100, dl=5, dw=5, dh=5, handling=0):
    return struct.pack(ITEM, category, quantity - 1, price, weight, flags,
                       warehouse, shelf, dl, dw, dh, handling)


def build(outdir):
    outdir.mkdir(parents=True, exist_ok=True)
    (outdir / "standard.bin").write_bytes(
        header(count=2) + item(3, 2, 100, 5, 32) + item(0, 3, 50, 3, 0))
    (outdir / "express.bin").write_bytes(
        header(service=1, slot=6, count=1, deadline=1200) + item(15, 1, 30, 2, 0))
    (outdir / "pickup.bin").write_bytes(
        header(service=4, dest=3, origin=3, count=1) + item(3, 1, 80, 3, 0))
    (outdir / "freight.bin").write_bytes(
        header(service=5, flags2=16, count=1, budget=9000)
        + item(13, 1, 400, 40, 8, 3, 200, 40, 30, 30, 0))
    (outdir / "hazmat.bin").write_bytes(
        header(count=1, budget=9000) + item(8, 2, 200, 20, 4))
    (outdir / "cold.bin").write_bytes(
        header(count=1, slot=8) + item(11, 4, 40, 8, 2))
    (outdir / "bulk.bin").write_bytes(
        header(service=6, flags2=16, count=3, budget=9000)
        + item(13, 2, 150, 30, 8) + item(2, 1, 300, 25, 8) + item(13, 1, 120, 20, 8))
    (outdir / "subscription.bin").write_bytes(
        header(service=7, tier=5, count=1) + item(3, 1, 60, 2, 32))
    (outdir / "medicine.bin").write_bytes(
        header(count=1) + item(5, 1, 150, 1, 0))
    (outdir / "alcohol.bin").write_bytes(
        header(tier=0, count=1) + item(6, 1, 200, 6, 0))
    print("wrote corpus to", outdir)


def build_bugs(outdir):
    """Generate one trigger input per planted bug (for verification only)."""
    outdir.mkdir(parents=True, exist_ok=True)
    # Bug A: vehicleType > 7（courier.cpp）
    (outdir / "bug-A-courier.bin").write_bytes(header(count=1, vehicle=8) + item())
    # Bug B: escrow + installments=0（payment.cpp）
    (outdir / "bug-B-payment.bin").write_bytes(header(count=1, payment=7, install=0) + item())
    # Bug C: 整单缺货 + 高退货 + 路由提示（inventory.cpp，类别9库存10，数量12）
    (outdir / "bug-C-inventory.bin").write_bytes(
        header(count=1, returns=200, hints=4) + item(9, 12, 10, 3, 0))
    # Bug D: hazardClass=0 + customsRegion=7（compliance.cpp）
    (outdir / "bug-D-compliance.bin").write_bytes(
        header(count=1, hazard=0, customs=7) + item())
    # Bug E: freight + 高会员 + 大额 + 券码3（pricing.cpp）
    (outdir / "bug-E-pricing.bin").write_bytes(
        header(service=5, tier=5, count=1, coupon=3, budget=9000, flags2=16)
        + item(13, 1, 2500, 40, 8, 3, 200, 40, 30, 30, 0))
    # Bug F: scheduled + weekend + 偏远 + 晚时段 + routeMode=3（routing.cpp）
    (outdir / "bug-F-routing.bin").write_bytes(
        header(service=3, flags2=4, addr=5, slot=20, route_mode=3, count=1) + item())
    print("wrote bug triggers to", outdir)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("output", type=Path)
    ap.add_argument("--bugs", action="store_true",
                    help="additionally write bug trigger inputs under <output>/../bugs")
    args = ap.parse_args()
    build(args.output)
    if args.bugs:
        build_bugs(args.output.parent / "bugs")


if __name__ == "__main__":
    main()
