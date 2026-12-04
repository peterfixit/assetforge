#pragma once
#include <QString>

namespace RuntimeLog {
// Every GUI launch creates a private, timestamped log with Qt messages and
// operational events, never tokens or record contents.
bool start(QString *error = nullptr);
QString path();
void event(const QString &category, const QString &status);
}
