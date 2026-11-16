#pragma once
#include <QJsonObject>
#include <QString>
#include <functional>
namespace cald {
QJsonObject fullCheck(const QString &root, const QString &index, const std::function<void(const QString &)> &progress = {});
}
