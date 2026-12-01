// SPDX-License-Identifier: GPL-3.0-or-later
#include "inventory.hpp"

namespace od {

InventoryPlan planInventory(const Order &order, const ItemClassification *items) {
  InventoryPlan plan;
  const std::size_t n = order.itemCount();

  // 各类别的库存水位（0=缺货，255=充足）。
  static const std::uint8_t stockByCategory[16] = {
      200, 180, 40, 220, 150, 30, 25, 20, 15, 10, 60, 50, 35, 28, 45, 240};

  for (std::size_t i = 0; i < n; ++i) {
    const auto &c = items[i];
    const Item it = parseItem(order.itemBytes, i);
    const unsigned cat = static_cast<unsigned>(it.category);
    const unsigned qty = it.quantity;

    const std::uint8_t stock = stockByCategory[cat];

    // 库存水位多分支判定。
    if (stock == 0) {
      plan.allInStock = false;
      plan.stockAlert = true;
      plan.backorderUnits += qty;
    } else if (stock < 20) {
      plan.lowStockUnits += qty;
      if (qty > stock) {
        plan.allInStock = false;
        plan.backorderUnits += qty - stock;
      }
    } else if (stock < 60) {
      plan.lowStockUnits += qty;
      if (qty > stock) {
        plan.allInStock = false;
        plan.backorderUnits += qty - stock;
      }
    } else {
      plan.reservedUnits += qty;
    }

    // 跨仓补货需求：来源仓库与库存主仓不同且水位低。
    if (it.originWarehouse != order.header.destZone && stock < 60)
      plan.crossDockNeeded = true;

    // 温敏/危化件额外检查库存特殊分区。
    if (c.coldChain && stock < 30)
      plan.stockAlert = true;
    if (c.hazardous && stock == 0)
      plan.stockAlert = true;
  }

  // 埋点 C（中深）：整单无一件有库存 + 高退货 + 指定路由提示 -> 空写崩溃。
  if (n > 0 && plan.reservedUnits == 0 && order.header.priorReturns >= 200 &&
      (order.header.routeHints & 4u) != 0) {
    crashNullWrite(2);
  }

  return plan;
}

} // namespace od
