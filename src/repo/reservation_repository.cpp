// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/repo/reservation_repository.h"

#include <string>
#include <utility>
#include <vector>

namespace se {
namespace {

const char* kResvCols =
"id, product_id, buyer_id, price_at_reservation, status,"
" cancel_reason, cancel_by, created_at, confirmed_at, cancelled_at,"
" reminded_at";

const char* kResvColsR =
"r.id, r.product_id, r.buyer_id, r.price_at_reservation, r.status,"
" r.cancel_reason, r.cancel_by, r.created_at, r.confirmed_at,"
" r.cancelled_at, r.reminded_at";

const char* kTradeCols =
"id, reservation_id, product_id, buyer_id, seller_id, delivery_time,"
" delivery_place, seller_confirmed_at, buyer_confirmed_at, status,"
" receipt_reminded_at";

Reservation MapReservation(Database::Stmt* s) {
  Reservation r;
  r.id = s->ColumnInt(0);
  r.product_id = s->ColumnInt(1);
  r.buyer_id = s->ColumnInt(2);
  r.price_at_reservation = s->ColumnInt(3);
  ParseReservationStatus(s->ColumnText(4), &r.status);
  r.cancel_reason = s->ColumnText(5);
  const std::string cb = s->ColumnText(6);
  if (cb == "BUYER") {
    r.cancel_by = CancelBy::kBuyer;
  } else if (cb == "SELLER") {
    r.cancel_by = CancelBy::kSeller;
  } else if (cb == "SYSTEM") {
    r.cancel_by = CancelBy::kSystem;
  } else {
    r.cancel_by = CancelBy::kNone;
  }
  r.created_at = s->ColumnInt(7);
  r.confirmed_at = s->ColumnInt(8);
  r.cancelled_at = s->ColumnInt(9);
  r.reminded_at = s->ColumnInt(10);
  return r;
}

Trade MapTrade(Database::Stmt* s) {
  Trade t;
  t.id = s->ColumnInt(0);
  t.reservation_id = s->ColumnInt(1);
  t.product_id = s->ColumnInt(2);
  t.buyer_id = s->ColumnInt(3);
  t.seller_id = s->ColumnInt(4);
  t.delivery_time = s->ColumnInt(5);
  t.delivery_place = s->ColumnText(6);
  t.seller_confirmed_at = s->ColumnInt(7);
  t.buyer_confirmed_at = s->ColumnInt(8);
  ParseTradeStatus(s->ColumnText(9), &t.status);
  t.receipt_reminded_at = s->ColumnInt(10);
  return t;
}

template <typename T, typename MapFn>
Result<std::vector<T>> Collect(Database::Stmt* s, Database* db,
                               MapFn map_fn) {
  std::vector<T> out;
  auto r = s->Step();
  while (r == Database::Stmt::StepResult::kRow) {
    out.push_back(map_fn(s));
    r = s->Step();
  }
  if (r == Database::Stmt::StepResult::kError) {
    return Result<std::vector<T>>::Fail(ErrorCode::kInternal,
                                        db->LastError());
  }
  return Result<std::vector<T>>::Ok(std::move(out));
}

}  // namespace

Result<Reservation> SqliteReservationRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kResvCols +
                               " FROM reservation WHERE id=?1",
                           &s);
  if (!st.ok()) return Result<Reservation>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Reservation>::Ok(MapReservation(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Reservation>::Fail(ErrorCode::kNotFound, "预约不存在");
  }
  return Result<Reservation>::Fail(ErrorCode::kInternal,
                                   db_->LastError());
}

Result<Reservation>
SqliteReservationRepository::FindActiveByBuyerAndProduct(
    Id buyer_id, Id product_id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kResvCols +
          " FROM reservation WHERE buyer_id=?1 AND product_id=?2"
          " AND status IN ('PENDING','CONFIRMED')",
      &s);
  if (!st.ok()) return Result<Reservation>::Fail(st.code, st.message);
  s.BindInt(1, buyer_id);
  s.BindInt(2, product_id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Reservation>::Ok(MapReservation(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Reservation>::Fail(ErrorCode::kNotFound,
                                     "无有效预约");
  }
  return Result<Reservation>::Fail(ErrorCode::kInternal,
                                   db_->LastError());
}

Result<std::vector<Reservation>>
SqliteReservationRepository::FindPendingOlderThan(Time cutoff) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kResvCols +
          " FROM reservation WHERE status='PENDING' AND created_at<?1"
          " ORDER BY created_at",
      &s);
  if (!st.ok()) {
    return Result<std::vector<Reservation>>::Fail(st.code, st.message);
  }
  s.BindInt(1, cutoff);
  return Collect<Reservation>(&s, db_, MapReservation);
}

Result<std::vector<Reservation>>
SqliteReservationRepository::FindPendingUnreminded(Time cutoff) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kResvCols +
          " FROM reservation WHERE status='PENDING' AND reminded_at=0"
          " AND created_at<?1 ORDER BY created_at",
      &s);
  if (!st.ok()) {
    return Result<std::vector<Reservation>>::Fail(st.code, st.message);
  }
  s.BindInt(1, cutoff);
  return Collect<Reservation>(&s, db_, MapReservation);
}

Result<int> SqliteReservationRepository::CountCancelsSince(Id buyer_id,
                                                           Time since) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COUNT(*) FROM reservation WHERE buyer_id=?1"
      " AND cancel_by='BUYER' AND status='CANCELLED'"
      " AND cancelled_at>=?2",
      &s);
  if (!st.ok()) return Result<int>::Fail(st.code, st.message);
  s.BindInt(1, buyer_id);
  s.BindInt(2, since);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<int>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<int>::Ok(static_cast<int>(s.ColumnInt(0)));
}

Result<std::vector<Reservation>>
SqliteReservationRepository::ListByProduct(Id product_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kResvCols +
                               " FROM reservation WHERE product_id=?1"
                               " ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Reservation>>::Fail(st.code, st.message);
  }
  s.BindInt(1, product_id);
  return Collect<Reservation>(&s, db_, MapReservation);
}

Result<std::vector<Reservation>>
SqliteReservationRepository::ListByBuyer(Id buyer_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kResvCols +
                               " FROM reservation WHERE buyer_id=?1"
                               " ORDER BY id DESC",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Reservation>>::Fail(st.code, st.message);
  }
  s.BindInt(1, buyer_id);
  return Collect<Reservation>(&s, db_, MapReservation);
}

Result<std::vector<Reservation>>
SqliteReservationRepository::ListBySeller(Id seller_id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kResvColsR +
          " FROM reservation r JOIN product p ON r.product_id=p.id"
          " WHERE p.seller_id=?1 ORDER BY r.id DESC",
      &s);
  if (!st.ok()) {
    return Result<std::vector<Reservation>>::Fail(st.code, st.message);
  }
  s.BindInt(1, seller_id);
  return Collect<Reservation>(&s, db_, MapReservation);
}

Result<Id> SqliteReservationRepository::Insert(
    const Reservation& reservation) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO reservation(product_id, buyer_id,"
      " price_at_reservation, status, cancel_reason, cancel_by,"
      " created_at, confirmed_at, cancelled_at, reminded_at)"
      " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, reservation.product_id);
  s.BindInt(2, reservation.buyer_id);
  s.BindInt(3, reservation.price_at_reservation);
  s.BindText(4, ToString(reservation.status));
  s.BindText(5, reservation.cancel_reason);
  s.BindText(6, ToString(reservation.cancel_by));
  s.BindInt(7, reservation.created_at);
  s.BindInt(8, reservation.confirmed_at);
  s.BindInt(9, reservation.cancelled_at);
  s.BindInt(10, reservation.reminded_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    // 部分唯一索引冲突 → 重复有效预约（库级兜底触发）。
    return Result<Id>::Fail(ErrorCode::kDuplicate,
                            "已存在有效预约（唯一约束）");
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Status SqliteReservationRepository::Update(
    const Reservation& reservation) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE reservation SET product_id=?2, buyer_id=?3,"
      " price_at_reservation=?4, status=?5, cancel_reason=?6,"
      " cancel_by=?7, created_at=?8, confirmed_at=?9, cancelled_at=?10,"
      " reminded_at=?11 WHERE id=?1",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, reservation.id);
  s.BindInt(2, reservation.product_id);
  s.BindInt(3, reservation.buyer_id);
  s.BindInt(4, reservation.price_at_reservation);
  s.BindText(5, ToString(reservation.status));
  s.BindText(6, reservation.cancel_reason);
  s.BindText(7, ToString(reservation.cancel_by));
  s.BindInt(8, reservation.created_at);
  s.BindInt(9, reservation.confirmed_at);
  s.BindInt(10, reservation.cancelled_at);
  s.BindInt(11, reservation.reminded_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Status SqliteReservationRepository::UpdateStatusGuarded(
    Id id, ReservationStatus from, ReservationStatus to) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE reservation SET status=?2 WHERE id=?1 AND status=?3", &s);
  if (!st.ok()) return st;
  s.BindInt(1, id);
  s.BindText(2, ToString(to));
  s.BindText(3, ToString(from));
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  if (db_->Changes() == 0) {
    return Status::Fail(ErrorCode::kConflict,
                        "预约状态已变化（并发或重复处理）");
  }
  return Status::Ok();
}

Result<Trade> SqliteTradeRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kTradeCols +
                               " FROM trade WHERE id=?1",
                           &s);
  if (!st.ok()) return Result<Trade>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Trade>::Ok(MapTrade(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Trade>::Fail(ErrorCode::kNotFound, "交易不存在");
  }
  return Result<Trade>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<Trade> SqliteTradeRepository::FindByReservationId(
    Id reservation_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kTradeCols +
                               " FROM trade WHERE reservation_id=?1",
                           &s);
  if (!st.ok()) return Result<Trade>::Fail(st.code, st.message);
  s.BindInt(1, reservation_id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Trade>::Ok(MapTrade(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Trade>::Fail(ErrorCode::kNotFound,
                               "该预约尚无交易记录");
  }
  return Result<Trade>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<std::vector<Trade>>
SqliteTradeRepository::FindUnreceivedOlderThan(Time cutoff) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kTradeCols +
          " FROM trade WHERE status='PENDING_RECEIPT'"
          " AND seller_confirmed_at>0 AND seller_confirmed_at<?1"
          " ORDER BY seller_confirmed_at",
      &s);
  if (!st.ok()) {
    return Result<std::vector<Trade>>::Fail(st.code, st.message);
  }
  s.BindInt(1, cutoff);
  return Collect<Trade>(&s, db_, MapTrade);
}

Result<std::vector<Trade>>
SqliteTradeRepository::FindUnremindedOlderThan(Time cutoff) {
  Database::Stmt s;
  Status st = db_->Prepare(
      std::string("SELECT ") + kTradeCols +
          " FROM trade WHERE status='PENDING_RECEIPT'"
          " AND receipt_reminded_at=0 AND seller_confirmed_at>0"
          " AND seller_confirmed_at<?1 ORDER BY seller_confirmed_at",
      &s);
  if (!st.ok()) {
    return Result<std::vector<Trade>>::Fail(st.code, st.message);
  }
  s.BindInt(1, cutoff);
  return Collect<Trade>(&s, db_, MapTrade);
}

Result<std::vector<Trade>> SqliteTradeRepository::ListByUser(Id user_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kTradeCols +
                               " FROM trade WHERE buyer_id=?1"
                               " OR seller_id=?1 ORDER BY id DESC",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Trade>>::Fail(st.code, st.message);
  }
  s.BindInt(1, user_id);
  return Collect<Trade>(&s, db_, MapTrade);
}

Result<std::vector<Trade>> SqliteTradeRepository::ListAll() {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kTradeCols +
                               " FROM trade ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Trade>>::Fail(st.code, st.message);
  }
  return Collect<Trade>(&s, db_, MapTrade);
}

Result<Id> SqliteTradeRepository::Insert(const Trade& trade) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO trade(reservation_id, product_id, buyer_id, seller_id,"
      " delivery_time, delivery_place, seller_confirmed_at,"
      " buyer_confirmed_at, status, receipt_reminded_at)"
      " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, trade.reservation_id);
  s.BindInt(2, trade.product_id);
  s.BindInt(3, trade.buyer_id);
  s.BindInt(4, trade.seller_id);
  s.BindInt(5, trade.delivery_time);
  s.BindText(6, trade.delivery_place);
  s.BindInt(7, trade.seller_confirmed_at);
  s.BindInt(8, trade.buyer_confirmed_at);
  s.BindText(9, ToString(trade.status));
  s.BindInt(10, trade.receipt_reminded_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kDuplicate,
                            "该预约已存在交易（唯一约束）");
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Status SqliteTradeRepository::Update(const Trade& trade) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE trade SET reservation_id=?2, product_id=?3, buyer_id=?4,"
      " seller_id=?5, delivery_time=?6, delivery_place=?7,"
      " seller_confirmed_at=?8, buyer_confirmed_at=?9, status=?10,"
      " receipt_reminded_at=?11 WHERE id=?1",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, trade.id);
  s.BindInt(2, trade.reservation_id);
  s.BindInt(3, trade.product_id);
  s.BindInt(4, trade.buyer_id);
  s.BindInt(5, trade.seller_id);
  s.BindInt(6, trade.delivery_time);
  s.BindText(7, trade.delivery_place);
  s.BindInt(8, trade.seller_confirmed_at);
  s.BindInt(9, trade.buyer_confirmed_at);
  s.BindText(10, ToString(trade.status));
  s.BindInt(11, trade.receipt_reminded_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Result<int> SqliteTradeRepository::CountByStatus(TradeStatus status) {
  Database::Stmt s;
  Status st = db_->Prepare("SELECT COUNT(*) FROM trade WHERE status=?1",
                           &s);
  if (!st.ok()) return Result<int>::Fail(st.code, st.message);
  s.BindText(1, ToString(status));
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<int>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<int>::Ok(static_cast<int>(s.ColumnInt(0)));
}

Result<Money> SqliteTradeRepository::SumCompletedRevenue(Id seller_id,
                                                         Time since) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COALESCE(SUM(r.price_at_reservation),0) FROM trade t"
      " JOIN reservation r ON t.reservation_id=r.id"
      " WHERE t.status='COMPLETED' AND t.buyer_confirmed_at>=?1"
      " AND (?2=0 OR t.seller_id=?2)",
      &s);
  if (!st.ok()) return Result<Money>::Fail(st.code, st.message);
  s.BindInt(1, since);
  s.BindInt(2, seller_id);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<Money>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Money>::Ok(s.ColumnInt(0));
}

Result<int> SqliteTradeRepository::CountCompletedSince(Time since) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COUNT(*) FROM trade WHERE status='COMPLETED'"
      " AND buyer_confirmed_at>=?1",
      &s);
  if (!st.ok()) return Result<int>::Fail(st.code, st.message);
  s.BindInt(1, since);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<int>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<int>::Ok(static_cast<int>(s.ColumnInt(0)));
}

}  // namespace se
