// Copyright 2026 Yin Yue (241220076). All rights reserved.
#include <string>

#include "se/domain/state_machine.h"

namespace se {

std::string ToString(ProductEvent e) {
  switch (e) {
    case ProductEvent::kSubmit: return "SUBMIT";
    case ProductEvent::kWithdraw: return "WITHDRAW";
    case ProductEvent::kApprove: return "APPROVE";
    case ProductEvent::kReject: return "REJECT";
    case ProductEvent::kPublish: return "PUBLISH";
    case ProductEvent::kEditKey: return "EDIT_KEY";
    case ProductEvent::kConfirm: return "CONFIRM";
    case ProductEvent::kCancelDeal: return "CANCEL_DEAL";
    case ProductEvent::kOffShelf: return "OFF_SHELF";
    case ProductEvent::kRelist: return "RELIST";
    case ProductEvent::kBan: return "BAN";
    case ProductEvent::kComplete: return "COMPLETE";
  }
  return "UNKNOWN";
}

ProductStateMachine::ProductStateMachine() {
  // 逐条对照状态图一（含 * 号设计假设，见实验二报告3.4节）。
  allowed_[{ProductStatus::kDraft, ProductEvent::kSubmit}] =
      ProductStatus::kPendingReview;
  allowed_[{ProductStatus::kPendingReview, ProductEvent::kWithdraw}] =
      ProductStatus::kDraft;
  allowed_[{ProductStatus::kPendingReview, ProductEvent::kReject}] =
      ProductStatus::kRejected;
  allowed_[{ProductStatus::kPendingReview, ProductEvent::kApprove}] =
      ProductStatus::kApproved;
  allowed_[{ProductStatus::kRejected, ProductEvent::kSubmit}] =
      ProductStatus::kPendingReview;
  allowed_[{ProductStatus::kApproved, ProductEvent::kPublish}] =
      ProductStatus::kOnSale;
  allowed_[{ProductStatus::kApproved, ProductEvent::kEditKey}] =
      ProductStatus::kPendingReview;
  // 在售修改关键信息：重新审核期间暂时下架（设计假设1）。
  allowed_[{ProductStatus::kOnSale, ProductEvent::kEditKey}] =
      ProductStatus::kPendingReview;
  allowed_[{ProductStatus::kOnSale, ProductEvent::kConfirm}] =
      ProductStatus::kReserved;
  allowed_[{ProductStatus::kOnSale, ProductEvent::kOffShelf}] =
      ProductStatus::kOffShelf;
  // 已确认预约取消后商品回到在售（设计假设2）。
  allowed_[{ProductStatus::kReserved, ProductEvent::kCancelDeal}] =
      ProductStatus::kOnSale;
  allowed_[{ProductStatus::kReserved, ProductEvent::kComplete}] =
      ProductStatus::kSold;
  allowed_[{ProductStatus::kReserved, ProductEvent::kOffShelf}] =
      ProductStatus::kOffShelf;
  // 主动下架可免审核重新上架（设计假设3，关键信息未变时）。
  allowed_[{ProductStatus::kOffShelf, ProductEvent::kRelist}] =
      ProductStatus::kApproved;
  allowed_[{ProductStatus::kOffShelf, ProductEvent::kEditKey}] =
      ProductStatus::kPendingReview;
  allowed_[{ProductStatus::kPendingReview, ProductEvent::kBan}] =
      ProductStatus::kBanned;
  allowed_[{ProductStatus::kApproved, ProductEvent::kBan}] =
      ProductStatus::kBanned;
  allowed_[{ProductStatus::kOnSale, ProductEvent::kBan}] =
      ProductStatus::kBanned;
  allowed_[{ProductStatus::kReserved, ProductEvent::kBan}] =
      ProductStatus::kBanned;
  // kSold / kBanned 为终态：无任何出边。
}

Status ProductStateMachine::Transition(ProductStatus from,
                                       ProductEvent event,
                                       ProductStatus* out) const {
  auto it = allowed_.find({from, event});
  if (it == allowed_.end()) {
    return Status::Fail(
        ErrorCode::kStateInvalid,
        "商品状态[" + ProductStatusZh(from) + "]不允许操作[" +
            ToString(event) + "]");
  }
  *out = it->second;
  return Status::Ok();
}

std::string ToString(ReservationEvent e) {
  switch (e) {
    case ReservationEvent::kConfirm: return "CONFIRM";
    case ReservationEvent::kCancel: return "CANCEL";
    case ReservationEvent::kExpire: return "EXPIRE";
    case ReservationEvent::kInvalidate: return "INVALIDATE";
    case ReservationEvent::kComplete: return "COMPLETE";
  }
  return "UNKNOWN";
}

ReservationStateMachine::ReservationStateMachine() {
  // 逐条对照状态图二。
  allowed_[{ReservationStatus::kPending, ReservationEvent::kConfirm}] =
      ReservationStatus::kConfirmed;
  allowed_[{ReservationStatus::kPending, ReservationEvent::kCancel}] =
      ReservationStatus::kCancelled;
  allowed_[{ReservationStatus::kConfirmed, ReservationEvent::kCancel}] =
      ReservationStatus::kCancelled;
  allowed_[{ReservationStatus::kPending, ReservationEvent::kExpire}] =
      ReservationStatus::kExpired;
  allowed_[{ReservationStatus::kPending,
            ReservationEvent::kInvalidate}] =
      ReservationStatus::kInvalidated;
  allowed_[{ReservationStatus::kConfirmed,
            ReservationEvent::kComplete}] =
      ReservationStatus::kCompleted;
  // kCancelled/kExpired/kInvalidated/kCompleted 为终态。
}

Status ReservationStateMachine::Transition(ReservationStatus from,
                                           ReservationEvent event,
                                           ReservationStatus* out) const {
  auto it = allowed_.find({from, event});
  if (it == allowed_.end()) {
    return Status::Fail(
        ErrorCode::kStateInvalid,
        "预约状态[" + ReservationStatusZh(from) + "]不允许操作[" +
            ToString(event) + "]");
  }
  *out = it->second;
  return Status::Ok();
}

}  // namespace se
