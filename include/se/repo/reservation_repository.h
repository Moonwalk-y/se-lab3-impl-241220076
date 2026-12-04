// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 预约与交易仓储：接口对应 UML ReservationRepository / TradeRepository。
// 预约唯一有效约束由部分唯一索引 uq_resv_active 在库级兜底（REQ-014）。
#ifndef SE_REPO_RESERVATION_REPOSITORY_H_
#define SE_REPO_RESERVATION_REPOSITORY_H_

#include <vector>

#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"

namespace se {

class ReservationRepository {
 public:
  virtual ~ReservationRepository() = default;
  virtual Result<Reservation> FindById(Id id) = 0;
  // 有效预约 = PENDING/CONFIRMED；不存在返回 kNotFound。
  virtual Result<Reservation> FindActiveByBuyerAndProduct(
      Id buyer_id, Id product_id) = 0;
  virtual Result<std::vector<Reservation>> FindPendingOlderThan(
      Time cutoff) = 0;
  // 24h 提醒扫描：仍 PENDING、未提醒过、创建时间早于 cutoff。
  virtual Result<std::vector<Reservation>> FindPendingUnreminded(
      Time cutoff) = 0;
  // 滚动24h买家主动取消计数（REQ-008）。
  virtual Result<int> CountCancelsSince(Id buyer_id, Time since) = 0;
  virtual Result<std::vector<Reservation>> ListByProduct(Id product_id) = 0;
  virtual Result<std::vector<Reservation>> ListByBuyer(Id buyer_id) = 0;
  virtual Result<std::vector<Reservation>> ListBySeller(Id seller_id) = 0;
  virtual Result<Id> Insert(const Reservation& reservation) = 0;
  virtual Status Update(const Reservation& reservation) = 0;
  // 守卫更新：仅当当前状态==from 时迁移，防并发/重复处理（幂等）。
  virtual Status UpdateStatusGuarded(Id id, ReservationStatus from,
                                     ReservationStatus to) = 0;
};

class SqliteReservationRepository : public ReservationRepository {
 public:
  explicit SqliteReservationRepository(Database* db) : db_(db) {}
  Result<Reservation> FindById(Id id) override;
  Result<Reservation> FindActiveByBuyerAndProduct(Id buyer_id,
                                                  Id product_id) override;
  Result<std::vector<Reservation>> FindPendingOlderThan(
      Time cutoff) override;
  Result<std::vector<Reservation>> FindPendingUnreminded(
      Time cutoff) override;
  Result<int> CountCancelsSince(Id buyer_id, Time since) override;
  Result<std::vector<Reservation>> ListByProduct(Id product_id) override;
  Result<std::vector<Reservation>> ListByBuyer(Id buyer_id) override;
  Result<std::vector<Reservation>> ListBySeller(Id seller_id) override;
  Result<Id> Insert(const Reservation& reservation) override;
  Status Update(const Reservation& reservation) override;
  Status UpdateStatusGuarded(Id id, ReservationStatus from,
                             ReservationStatus to) override;

 private:
  Database* db_;
};

class TradeRepository {
 public:
  virtual ~TradeRepository() = default;
  virtual Result<Trade> FindById(Id id) = 0;
  virtual Result<Trade> FindByReservationId(Id reservation_id) = 0;
  // 48h 提醒 / 7天移交扫描：PENDING_RECEIPT 且卖家确认早于 cutoff。
  virtual Result<std::vector<Trade>> FindUnreceivedOlderThan(
      Time cutoff) = 0;
  virtual Result<std::vector<Trade>> FindUnremindedOlderThan(
      Time cutoff) = 0;
  virtual Result<std::vector<Trade>> ListByUser(Id user_id) = 0;
  virtual Result<std::vector<Trade>> ListAll() = 0;
  virtual Result<Id> Insert(const Trade& trade) = 0;
  virtual Status Update(const Trade& trade) = 0;
  virtual Result<int> CountByStatus(TradeStatus status) = 0;
  // 成交额按预约价格快照汇总（seller_id=0 表示全平台）。
  virtual Result<Money> SumCompletedRevenue(Id seller_id, Time since) = 0;
  virtual Result<int> CountCompletedSince(Time since) = 0;
};

class SqliteTradeRepository : public TradeRepository {
 public:
  explicit SqliteTradeRepository(Database* db) : db_(db) {}
  Result<Trade> FindById(Id id) override;
  Result<Trade> FindByReservationId(Id reservation_id) override;
  Result<std::vector<Trade>> FindUnreceivedOlderThan(Time cutoff) override;
  Result<std::vector<Trade>> FindUnremindedOlderThan(Time cutoff) override;
  Result<std::vector<Trade>> ListByUser(Id user_id) override;
  Result<std::vector<Trade>> ListAll() override;
  Result<Id> Insert(const Trade& trade) override;
  Status Update(const Trade& trade) override;
  Result<int> CountByStatus(TradeStatus status) override;
  Result<Money> SumCompletedRevenue(Id seller_id, Time since) override;
  Result<int> CountCompletedSince(Time since) override;

 private:
  Database* db_;
};

}  // namespace se

#endif  // SE_REPO_RESERVATION_REPOSITORY_H_
