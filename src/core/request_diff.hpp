#pragma once

#include "core/models.hpp"

#include <QList>
#include <QString>

namespace core {

struct RequestDiffField {
    QString section; // General | Auth | Params | Headers | Body | Scripts | Settings
    QString name;
    QString leftValue;
    QString rightValue;
    QString status;  // same | changed | added | removed
};

// Serializes a RequestItem into deterministic, diff-friendly text (suitable for LCS DiffDialog).
QString formatRequestForDiff(const RequestItem& item);

// Computes structured field-by-field differences between two RequestItems.
QList<RequestDiffField> compareRequests(const RequestItem& left, const RequestItem& right);

} // namespace core
