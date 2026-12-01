// SPDX-License-Identifier: GPL-3.0-or-later
#include "warehouse.hpp"

namespace od {

WarehousePlan planWarehouses(const Order &order, const ItemClassification *items) {
  WarehousePlan plan;
  const std::size_t n = order.itemCount();

  // 记录出现的仓库编号（位图）。
  unsigned warehouseBits = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const auto &c = items[i];
    const Item it = parseItem(order.itemBytes, i);

    plan.totals.subtotal += c.lineSubtotal;
    plan.totals.weight += c.weight;
    plan.totals.volume += c.volume;
    plan.totals.coldUnits += c.coldChain ? 1u : 0u;
    plan.totals.fragileUnits += c.fragile ? 1u : 0u;
    plan.totals.hazardousUnits += c.hazardous ? 1u : 0u;
    plan.totals.restrictedUnits += c.restricted ? 1u : 0u;
    plan.totals.oversizedUnits += c.oversized ? 1u : 0u;
    plan.totals.serializedUnits += c.serialized ? 1u : 0u;
    plan.totals.dangerousUnits += c.dangerous ? 1u : 0u;
    plan.totals.ageRestrictedUnits += c.ageRestricted ? 1u : 0u;
    plan.totals.prescriptionUnits += c.prescription ? 1u : 0u;

    // 仓库编号、跨仓、冷链仓、危化仓、异地仓。
    warehouseBits |= 1u << (it.originWarehouse & 15u);

    if (it.originWarehouse != order.header.destZone)
      plan.totals.remoteUnits += 1;

    if (c.coldChain && (it.originWarehouse & 3u) == 0)
      plan.anyColdWarehouse = true;
    if (c.hazardous && (it.originWarehouse & 3u) == 1)
      plan.anyHazmatWarehouse = true;
  }

  // 统计不同仓库数量。
  plan.distinctWarehouses = 0;
  for (unsigned i = 0; i < 16; ++i)
    if (warehouseBits & (1u << i))
      ++plan.distinctWarehouses;

  plan.singleWarehouse = plan.distinctWarehouses <= 1;
  plan.crossDock = plan.distinctWarehouses >= 3;

  // 容量上限：单仓重量/体积上限，超限触发罚分。
  const std::uint32_t capWeight = 2000 + order.header.destZone * 100;
  const std::uint32_t capVolume = 3000 + order.header.destZone * 200;
  if (plan.totals.weight > capWeight || plan.totals.volume > capVolume) {
    plan.overflow = true;
    plan.capacityPenalty = (plan.totals.weight > capWeight ? plan.totals.weight - capWeight : 0) +
                           (plan.totals.volume > capVolume ? plan.totals.volume - capVolume : 0);
  }

  return plan;
}

} // namespace od
