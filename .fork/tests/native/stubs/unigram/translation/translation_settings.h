#pragma once
// Only the application settings seam is replaced; tests compile the production
// protocol implementation and the generated donor catalog without a session.
#include "unigram/contracts/unigram_nagram_translation.h"
#include <QtCore/QJsonValue>
namespace Unigram::Translation {
using Provider = Donor::Provider;
QJsonValue Option(const QString &key);
QString AiKey();
QString AiModel();
QString AiUrl();
}
