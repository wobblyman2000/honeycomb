#pragma once

#include "core/Track.h"

#include <QString>
#include <QStringList>
#include <QVector>

namespace honeycomb {

struct CustomTagDef {
    QString name;       // e.g. "Occasion", "Label", "Country"
    QString fileTagKey; // e.g. "OCCASION" (written to TagLib PropertyMap)
};

struct VirtualTagDef {
    QString name;    // e.g. "Decade", "Quality"
    QString formula; // e.g. "$decade(<Year>)"
};

class CustomTagsManager {
public:
    static QVector<CustomTagDef> loadCustomTags();
    static void saveCustomTags(const QVector<CustomTagDef>& defs);

    static QVector<VirtualTagDef> loadVirtualTags();
    static void saveVirtualTags(const QVector<VirtualTagDef>& defs);

    // Evaluates a Virtual Tag formula on a Track without touching disk/DB
    static QString evaluateVirtualTag(const QString& formula, const Track& t);

    // JSON helpers for Track::customTags storage in SQLite
    static QString serializeCustomTags(const QMap<QString, QString>& map);
    static QMap<QString, QString> deserializeCustomTags(const QString& json);
};

} // namespace honeycomb
