// SPDX-License-Identifier: GPL-3.0-or-later
#include "compliance.hpp"
#include "courier.hpp"
#include "customer.hpp"
#include "decision.hpp"
#include "inventory.hpp"
#include "item.hpp"
#include "order.hpp"
#include "payment.hpp"
#include "pricing.hpp"
#include "routing.hpp"
#include "types.hpp"
#include "warehouse.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

namespace {

const char *outcomeName(od::Outcome o) {
  switch (o) {
  case od::Outcome::Approved: return "approved";
  case od::Outcome::Hold: return "hold";
  case od::Outcome::Rejected: return "rejected";
  }
  return "unknown";
}

} // namespace

int main(int argc, char **argv) {
  if (argc > 2) {
    std::fprintf(stderr, "usage: %s [order-file]\n", argv[0]);
    return 1;
  }
  const int fd = argc == 2 ? ::open(argv[1], O_RDONLY) : STDIN_FILENO;
  if (fd < 0) {
    std::perror("open order");
    return 1;
  }

  // 读取至多 kMaxInputSize 字节。
  std::uint8_t input[od::kMaxInputSize];
  std::size_t offset = 0;
  while (offset < sizeof(input)) {
    const ssize_t count =
        ::read(fd, input + offset, sizeof(input) - offset);
    if (count < 0) {
      if (errno == EINTR)
        continue;
      std::perror("read order");
      if (argc == 2)
        ::close(fd);
      return 1;
    }
    if (count == 0)
      break;
    offset += static_cast<std::size_t>(count);
  }
  if (argc == 2)
    ::close(fd);

  od::Order order;
  if (!od::parseOrder(input, offset, order)) {
    std::puts("invalid order");
    return 0;
  }

  // 分类每个条目。
  od::ItemClassification items[od::kMaxItems];
  for (std::size_t i = 0; i < order.itemCount(); ++i) {
    const od::Item it = od::parseItem(order.itemBytes, i);
    items[i] = od::classifyItem(it);
  }

  // 空单（无条目）。
  if (order.itemCount() == 0) {
    std::puts("empty order");
    return 0;
  }

  // 逐模块流水线。
  const od::WarehousePlan warehouse = od::planWarehouses(order, items);
  const od::RoutePlan route = od::planRoute(order, warehouse);
  const od::PriceQuote quote = od::quotePrice(order, route, warehouse);
  const od::CustomerCheck customer = od::verifyCustomer(order, warehouse, quote);
  const od::InventoryPlan inventory = od::planInventory(order, items);
  const od::CourierPlan courier = od::planCourier(order, route, warehouse);
  const od::PaymentPlan payment = od::processPayment(order, quote, customer);
  const od::CompliancePlan compliance = od::checkCompliance(order, warehouse);
  const od::Decision decision =
      od::makeDecision(order, route, quote, customer, warehouse);

  // 输出：服务类型 + 结果 + 原因 + 最终费用 + 各模块状态。
  std::printf("%s %s (%s) fee=%u subtotal=%u budget=%u inv=%s courier=%s pay=%s cmp=%s\n",
              od::serviceName(order.header.service), outcomeName(decision.outcome),
              decision.reason, quote.finalFee, warehouse.totals.subtotal,
              order.header.budget,
              inventory.allInStock ? "ok" : "backorder",
              courier.feasible ? "ok" : "no-courier",
              payment.approved ? "ok" : "pay-fail",
              compliance.compliant ? "ok" : "non-compliant");
  return 0;
}
