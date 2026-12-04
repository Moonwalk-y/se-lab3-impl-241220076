// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include "se/repo/moderation_repository.h"

#include <string>
#include <utility>
#include <vector>

namespace se {
namespace {

const char* kReportCols =
"id, reporter_id, target_type, target_id, reason, status, handler_id,"
" result, created_at";
const char* kPenaltyCols =
"id, user_id, type, reason, evidence_ref, operator_id, start_at,"
" end_at";
const char* kEvidenceCols =
"id, trade_id, uploader_id, file_url, description, uploaded_at";

Report MapReport(Database::Stmt* s) {
  Report r;
  r.id = s->ColumnInt(0);
  r.reporter_id = s->ColumnInt(1);
  ParseTargetType(s->ColumnText(2), &r.target_type);
  r.target_id = s->ColumnInt(3);
  r.reason = s->ColumnText(4);
  ParseReportStatus(s->ColumnText(5), &r.status);
  r.handler_id = s->ColumnInt(6);
  r.result = s->ColumnText(7);
  r.created_at = s->ColumnInt(8);
  return r;
}

Penalty MapPenalty(Database::Stmt* s) {
  Penalty p;
  p.id = s->ColumnInt(0);
  p.user_id = s->ColumnInt(1);
  ParsePenaltyType(s->ColumnText(2), &p.type);
  p.reason = s->ColumnText(3);
  p.evidence_ref = s->ColumnText(4);
  p.operator_id = s->ColumnInt(5);
  p.start_at = s->ColumnInt(6);
  p.end_at = s->ColumnInt(7);
  return p;
}

Evidence MapEvidence(Database::Stmt* s) {
  Evidence e;
  e.id = s->ColumnInt(0);
  e.trade_id = s->ColumnInt(1);
  e.uploader_id = s->ColumnInt(2);
  e.file_url = s->ColumnText(3);
  e.description = s->ColumnText(4);
  e.uploaded_at = s->ColumnInt(5);
  return e;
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

Result<Report> SqliteReportRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kReportCols +
                               " FROM report WHERE id=?1",
                           &s);
  if (!st.ok()) return Result<Report>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Report>::Ok(MapReport(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Report>::Fail(ErrorCode::kNotFound, "举报不存在");
  }
  return Result<Report>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<std::vector<Report>> SqliteReportRepository::ListByStatus(
    ReportStatus status) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kReportCols +
                               " FROM report WHERE status=?1"
                               " ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Report>>::Fail(st.code, st.message);
  }
  s.BindText(1, ToString(status));
  return Collect<Report>(&s, db_, MapReport);
}

Result<std::vector<Report>> SqliteReportRepository::ListAll() {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kReportCols +
                               " FROM report ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Report>>::Fail(st.code, st.message);
  }
  return Collect<Report>(&s, db_, MapReport);
}

Result<std::vector<Report>> SqliteReportRepository::ListByReporter(
    Id user_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kReportCols +
                               " FROM report WHERE reporter_id=?1"
                               " ORDER BY id DESC",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Report>>::Fail(st.code, st.message);
  }
  s.BindInt(1, user_id);
  return Collect<Report>(&s, db_, MapReport);
}

Result<bool> SqliteReportRepository::HasOpenTradeReport(Id trade_id) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "SELECT COUNT(*) FROM report WHERE target_type='TRADE'"
      " AND target_id=?1 AND status IN ('PENDING','INVESTIGATING')",
      &s);
  if (!st.ok()) return Result<bool>::Fail(st.code, st.message);
  s.BindInt(1, trade_id);
  if (s.Step() != Database::Stmt::StepResult::kRow) {
    return Result<bool>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<bool>::Ok(s.ColumnInt(0) > 0);
}

Result<Id> SqliteReportRepository::Insert(const Report& report) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO report(reporter_id, target_type, target_id, reason,"
      " status, handler_id, result, created_at)"
      " VALUES(?1,?2,?3,?4,?5,?6,?7,?8)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, report.reporter_id);
  s.BindText(2, ToString(report.target_type));
  s.BindInt(3, report.target_id);
  s.BindText(4, report.reason);
  s.BindText(5, ToString(report.status));
  s.BindInt(6, report.handler_id);
  s.BindText(7, report.result);
  s.BindInt(8, report.created_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Status SqliteReportRepository::Update(const Report& report) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "UPDATE report SET reporter_id=?2, target_type=?3, target_id=?4,"
      " reason=?5, status=?6, handler_id=?7, result=?8, created_at=?9"
      " WHERE id=?1",
      &s);
  if (!st.ok()) return st;
  s.BindInt(1, report.id);
  s.BindInt(2, report.reporter_id);
  s.BindText(3, ToString(report.target_type));
  s.BindInt(4, report.target_id);
  s.BindText(5, report.reason);
  s.BindText(6, ToString(report.status));
  s.BindInt(7, report.handler_id);
  s.BindText(8, report.result);
  s.BindInt(9, report.created_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Status::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Status::Ok();
}

Result<Penalty> SqlitePenaltyRepository::FindById(Id id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kPenaltyCols +
                               " FROM penalty WHERE id=?1",
                           &s);
  if (!st.ok()) return Result<Penalty>::Fail(st.code, st.message);
  s.BindInt(1, id);
  auto r = s.Step();
  if (r == Database::Stmt::StepResult::kRow) {
    return Result<Penalty>::Ok(MapPenalty(&s));
  }
  if (r == Database::Stmt::StepResult::kDone) {
    return Result<Penalty>::Fail(ErrorCode::kNotFound, "处罚不存在");
  }
  return Result<Penalty>::Fail(ErrorCode::kInternal, db_->LastError());
}

Result<std::vector<Penalty>> SqlitePenaltyRepository::ListByUser(
    Id user_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kPenaltyCols +
                               " FROM penalty WHERE user_id=?1"
                               " ORDER BY id DESC",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Penalty>>::Fail(st.code, st.message);
  }
  s.BindInt(1, user_id);
  return Collect<Penalty>(&s, db_, MapPenalty);
}

Result<std::vector<Penalty>> SqlitePenaltyRepository::ListByUserAndType(
    Id user_id, PenaltyType type) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kPenaltyCols +
                               " FROM penalty WHERE user_id=?1"
                               " AND type=?2 ORDER BY id DESC",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Penalty>>::Fail(st.code, st.message);
  }
  s.BindInt(1, user_id);
  s.BindText(2, ToString(type));
  return Collect<Penalty>(&s, db_, MapPenalty);
}

Result<std::vector<Penalty>> SqlitePenaltyRepository::ListAll() {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kPenaltyCols +
                               " FROM penalty ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Penalty>>::Fail(st.code, st.message);
  }
  return Collect<Penalty>(&s, db_, MapPenalty);
}

Result<Id> SqlitePenaltyRepository::Insert(const Penalty& penalty) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO penalty(user_id, type, reason, evidence_ref,"
      " operator_id, start_at, end_at) VALUES(?1,?2,?3,?4,?5,?6,?7)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, penalty.user_id);
  s.BindText(2, ToString(penalty.type));
  s.BindText(3, penalty.reason);
  s.BindText(4, penalty.evidence_ref);
  s.BindInt(5, penalty.operator_id);
  s.BindInt(6, penalty.start_at);
  s.BindInt(7, penalty.end_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

Result<std::vector<Evidence>> SqliteEvidenceRepository::ListByTrade(
    Id trade_id) {
  Database::Stmt s;
  Status st = db_->Prepare(std::string("SELECT ") + kEvidenceCols +
                               " FROM evidence WHERE trade_id=?1"
                               " ORDER BY id",
                           &s);
  if (!st.ok()) {
    return Result<std::vector<Evidence>>::Fail(st.code, st.message);
  }
  s.BindInt(1, trade_id);
  return Collect<Evidence>(&s, db_, MapEvidence);
}

Result<Id> SqliteEvidenceRepository::Insert(const Evidence& evidence) {
  Database::Stmt s;
  Status st = db_->Prepare(
      "INSERT INTO evidence(trade_id, uploader_id, file_url, description,"
      " uploaded_at) VALUES(?1,?2,?3,?4,?5)",
      &s);
  if (!st.ok()) return Result<Id>::Fail(st.code, st.message);
  s.BindInt(1, evidence.trade_id);
  s.BindInt(2, evidence.uploader_id);
  s.BindText(3, evidence.file_url);
  s.BindText(4, evidence.description);
  s.BindInt(5, evidence.uploaded_at);
  if (s.Step() != Database::Stmt::StepResult::kDone) {
    return Result<Id>::Fail(ErrorCode::kInternal, db_->LastError());
  }
  return Result<Id>::Ok(db_->LastInsertRowId());
}

}  // namespace se
