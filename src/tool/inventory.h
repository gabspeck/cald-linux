#pragma once
#include <QJsonObject>
#include <QString>
namespace cald {
struct InventoryResult { QString markdown; QJsonObject summary; };
InventoryResult inventory(const QString &root, const QString &evidencePath);
}
