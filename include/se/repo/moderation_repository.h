// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 监管仓储：举报 / 处罚 / 证据。
// ReportRepository、PenaltyRepository 为实现期补充接口
// （UML 仅画出 5 个核心仓储，监管域按同一模式扩展）。
#ifndef SE_REPO_MODERATION_REPOSITORY_H_
#define SE_REPO_MODERATION_REPOSITORY_H_

#include <vector>

#include "se/core/database.h"
#include "se/core/result.h"
#include "se/domain/entities.h"

namespace se {

class ReportRepository {
 public:
  virtual ~ReportRepository() = default;
  virtual Result<Report> FindById(Id id) = 0;
  virtual Result<std::vector<Report>> ListByStatus(ReportStatus s) = 0;
  virtual Result<std::vector<Report>> ListAll() = 0;
  virtual Result<std::vector<Report>> ListByReporter(Id user_id) = 0;
  // 同一交易是否已有未结纠纷（7天移交幂等，REQ-011）。
  virtual Result<bool> HasOpenTradeReport(Id trade_id) = 0;
  virtual Result<Id> Insert(const Report& report) = 0;
  virtual Status Update(const Report& report) = 0;
};

class SqliteReportRepository : public ReportRepository {
 public:
  explicit SqliteReportRepository(Database* db) : db_(db) {}
  Result<Report> FindById(Id id) override;
  Result<std::vector<Report>> ListByStatus(ReportStatus s) override;
  Result<std::vector<Report>> ListAll() override;
  Result<std::vector<Report>> ListByReporter(Id user_id) override;
  Result<bool> HasOpenTradeReport(Id trade_id) override;
  Result<Id> Insert(const Report& report) override;
  Status Update(const Report& report) override;

 private:
  Database* db_;
};

class PenaltyRepository {
 public:
  virtual ~PenaltyRepository() = default;
  virtual Result<Penalty> FindById(Id id) = 0;
  virtual Result<std::vector<Penalty>> ListByUser(Id user_id) = 0;
  virtual Result<std::vector<Penalty>> ListByUserAndType(
      Id user_id, PenaltyType type) = 0;
  virtual Result<std::vector<Penalty>> ListAll() = 0;
  virtual Result<Id> Insert(const Penalty& penalty) = 0;
};

class SqlitePenaltyRepository : public PenaltyRepository {
 public:
  explicit SqlitePenaltyRepository(Database* db) : db_(db) {}
  Result<Penalty> FindById(Id id) override;
  Result<std::vector<Penalty>> ListByUser(Id user_id) override;
  Result<std::vector<Penalty>> ListByUserAndType(Id user_id,
                                                 PenaltyType type) override;
  Result<std::vector<Penalty>> ListAll() override;
  Result<Id> Insert(const Penalty& penalty) override;

 private:
  Database* db_;
};

class EvidenceRepository {
 public:
  virtual ~EvidenceRepository() = default;
  virtual Result<std::vector<Evidence>> ListByTrade(Id trade_id) = 0;
  virtual Result<Id> Insert(const Evidence& evidence) = 0;
};

class SqliteEvidenceRepository : public EvidenceRepository {
 public:
  explicit SqliteEvidenceRepository(Database* db) : db_(db) {}
  Result<std::vector<Evidence>> ListByTrade(Id trade_id) override;
  Result<Id> Insert(const Evidence& evidence) override;

 private:
  Database* db_;
};

}  // namespace se

#endif  // SE_REPO_MODERATION_REPOSITORY_H_
