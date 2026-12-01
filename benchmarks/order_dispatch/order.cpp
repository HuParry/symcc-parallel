// SPDX-License-Identifier: GPL-3.0-or-later
#include "order.hpp"

namespace od {

bool parseOrder(const std::uint8_t *data, std::size_t size, Order &out) {
  if (size < kHeaderSize)
    return false;

  auto &h = out.header;
  h.service = static_cast<Service>(readU8(data, size, 0) & 7u);
  h.flags1 = readU8(data, size, 1);
  h.flags2 = readU8(data, size, 2);
  h.destZone = readU8(data, size, 3) & 15u;
  h.originZone = readU8(data, size, 4) & 15u;
  h.memberTier = readU8(data, size, 5) & 7u;
  h.timeSlot = readU8(data, size, 6) & 31u;
  h.payment = readU8(data, size, 7) & 7u;
  h.budget = readU16(data, size, 8);
  h.weightLimit = readU16(data, size, 10);
  h.volumeLimit = readU16(data, size, 12);
  h.itemCount = readU8(data, size, 14) & 31u;
  h.couponIndex = readU8(data, size, 15) & 15u;
  h.addressTier = readU8(data, size, 16) & 7u;
  h.routeHints = readU8(data, size, 17);
  h.deadlineMinutes = readU16(data, size, 18);
  h.customerHash = readU32(data, size, 20);
  h.loyaltyPoints = readU8(data, size, 24);
  h.creditScore = readU8(data, size, 25);
  h.priorReturns = readU8(data, size, 26);
  h.promoFlags = readU8(data, size, 27);

  // 扩展字段（原保留字节）。
  h.courierPrefs = readU8(data, size, 28);
  h.vehicleType = readU8(data, size, 29);
  h.installments = readU8(data, size, 30) & 15u;
  h.hazardClass = readU8(data, size, 31) & 7u;
  h.customsRegion = readU8(data, size, 32) & 7u;
  h.insuranceLevel = readU8(data, size, 33) & 7u;
  h.deliveryWindow = readU8(data, size, 34) & 7u;
  h.routeMode = readU8(data, size, 35) & 7u;

  const std::size_t items = h.itemCount;
  const std::size_t need = kHeaderSize + items * kItemSize;
  if (size < need)
    return false;

  std::memcpy(out.itemBytes, data + kHeaderSize, items * kItemSize);
  out.numItems = items;
  return true;
}

const char *serviceName(Service s) {
  switch (s) {
  case Service::Standard: return "standard";
  case Service::Express: return "express";
  case Service::SameDay: return "same-day";
  case Service::Scheduled: return "scheduled";
  case Service::Pickup: return "pickup";
  case Service::Freight: return "freight";
  case Service::Bulk: return "bulk";
  case Service::Subscription: return "subscription";
  }
  return "unknown";
}

} // namespace od
