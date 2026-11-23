#include "CustomTagsManager.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>

namespace honeycomb {

QVector<CustomTagDef> CustomTagsManager::loadCustomTags() {
    QSettings s("Honeycomb", "Honeycomb");
    const QByteArray raw = s.value("tags/customDefs").toByteArray();
    QVector<CustomTagDef> out;
    if (!raw.isEmpty()) {
        const QJsonArray arr = QJsonDocument::fromJson(raw).array();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            const QString name = o.value("name").toString().trimmed();
            if (!name.isEmpty()) {
                QString key = o.value("key").toString().trimmed().toUpper();
                if (key.isEmpty()) key = QString(name).toUpper().replace(' ', '_');
                out.append({name, key});
            }
        }
        return out;
    }
    // Helpful default slots (user can rename, add, or remove up to 16)
    return {
        {"Occasion", "OCCASION"},
        {"Style", "STYLE"},
        {"Label", "LABEL"}
    };
}

void CustomTagsManager::saveCustomTags(const QVector<CustomTagDef>& defs) {
    QJsonArray arr;
    for (const auto& d : defs) {
        if (d.name.trimmed().isEmpty()) continue;
        QString key = d.fileTagKey.trimmed().toUpper();
        if (key.isEmpty()) key = QString(d.name.trimmed()).toUpper().replace(' ', '_');
        arr.append(QJsonObject{{"name", d.name.trimmed()}, {"key", key}});
    }
    QSettings("Honeycomb", "Honeycomb").setValue("tags/customDefs", QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QVector<VirtualTagDef> CustomTagsManager::loadVirtualTags() {
    QSettings s("Honeycomb", "Honeycomb");
    const QByteArray raw = s.value("tags/virtualDefs").toByteArray();
    QVector<VirtualTagDef> out;
    if (!raw.isEmpty()) {
        const QJsonArray arr = QJsonDocument::fromJson(raw).array();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            const QString name = o.value("name").toString().trimmed();
            const QString formula = o.value("formula").toString().trimmed();
            if (!name.isEmpty() && !formula.isEmpty()) {
                out.append({name, formula});
            }
        }
        return out;
    }
    // Built-in MusicBee-style starter Virtual Tags
    return {
        {"Decade", "$decade(<Year>)"},
        {"Quality", "$quality(<Format>, <Bitrate>)"},
        {"First Letter", "$firstletter(<Album Artist>)"},
        {"Artist — Year", "<Album Artist> (<Year>)"}
    };
}

void CustomTagsManager::saveVirtualTags(const QVector<VirtualTagDef>& defs) {
    QJsonArray arr;
    for (const auto& d : defs) {
        if (d.name.trimmed().isEmpty() || d.formula.trimmed().isEmpty()) continue;
        arr.append(QJsonObject{{"name", d.name.trimmed()}, {"formula", d.formula.trimmed()}});
    }
    QSettings("Honeycomb", "Honeycomb").setValue("tags/virtualDefs", QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QString CustomTagsManager::evaluateVirtualTag(const QString& formula, const Track& t) {
    if (formula.trimmed().isEmpty()) return {};

    const QString albArtist = !t.albumArtist.isEmpty() ? t.albumArtist
                            : (!t.artist.isEmpty() ? t.artist : "Unknown Artist");

    QString out = formula;
    out.replace("<Album Artist>", albArtist, Qt::CaseInsensitive);
    out.replace("<Artist>", t.artist, Qt::CaseInsensitive);
    out.replace("<Album>", t.album, Qt::CaseInsensitive);
    out.replace("<Title>", t.title, Qt::CaseInsensitive);
    out.replace("<Genre>", t.genre, Qt::CaseInsensitive);
    out.replace("<Year>", t.year > 0 ? QString::number(t.year) : QString(), Qt::CaseInsensitive);
    out.replace("<Format>", t.format, Qt::CaseInsensitive);
    out.replace("<Bitrate>", t.bitrate > 0 ? QString::number(t.bitrate) : QString(), Qt::CaseInsensitive);
    out.replace("<Album Type>", t.albumType, Qt::CaseInsensitive);
    out.replace("<Mood>", t.mood, Qt::CaseInsensitive);
    out.replace("<Disc#>", QString::number(qMax(1, t.discNumber)), Qt::CaseInsensitive);
    out.replace("<Track#>", t.trackNumber > 0 ? QString("%1").arg(t.trackNumber, 2, 10, QChar('0')) : QString(), Qt::CaseInsensitive);
    out.replace("<Rating>", t.rating > 0 ? QString("★").repeated(t.rating) : QString("Unrated"), Qt::CaseInsensitive);

    // Replace <Custom:Name> tokens
    static const QRegularExpression customRe("<Custom:([^>]+)>", QRegularExpression::CaseInsensitiveOption);
    auto cit = customRe.globalMatch(out);
    QList<QPair<QString, QString>> customRepls;
    while (cit.hasNext()) {
        const auto m = cit.next();
        const QString cName = m.captured(1).trimmed();
        QString val;
        for (auto it = t.customTags.begin(); it != t.customTags.end(); ++it) {
            if (it.key().compare(cName, Qt::CaseInsensitive) == 0) {
                val = it.value();
                break;
            }
        }
        customRepls.append({m.captured(0), val});
    }
    for (const auto& pair : customRepls) {
        out.replace(pair.first, pair.second);
    }

    // Evaluate $decade(year)
    static const QRegularExpression decadeRe("\\$decade\\(([^)]*)\\)", QRegularExpression::CaseInsensitiveOption);
    while (true) {
        const auto m = decadeRe.match(out);
        if (!m.hasMatch()) break;
        const int yr = m.captured(1).trimmed().left(4).toInt();
        const QString rep = (yr >= 1900 && yr <= 2099) ? QString("%1s").arg((yr / 10) * 10) : QString("Unknown Decade");
        out.replace(m.capturedStart(), m.capturedLength(), rep);
    }

    // Evaluate $quality(format, bitrate)
    static const QRegularExpression qualRe("\\$quality\\(([^,)]*),([^)]*)\\)", QRegularExpression::CaseInsensitiveOption);
    while (true) {
        const auto m = qualRe.match(out);
        if (!m.hasMatch()) break;
        const QString fmt = m.captured(1).trimmed().toUpper();
        const int br = m.captured(2).trimmed().toInt();
        QString rep;
        if (fmt == "FLAC" || fmt == "WAV" || fmt == "WV" || fmt == "APE" || fmt == "AIFF" || fmt == "ALAC") {
            rep = "Lossless";
        } else if (br >= 256) {
            rep = "High (256k+)";
        } else if (br >= 160) {
            rep = "Standard (160–255k)";
        } else if (br > 0) {
            rep = "Compact (<160k)";
        } else {
            rep = "Unknown Quality";
        }
        out.replace(m.capturedStart(), m.capturedLength(), rep);
    }

    // Evaluate $firstletter(text)
    static const QRegularExpression flRe("\\$firstletter\\(([^)]*)\\)", QRegularExpression::CaseInsensitiveOption);
    while (true) {
        const auto m = flRe.match(out);
        if (!m.hasMatch()) break;
        const QString s = m.captured(1).trimmed();
        QString rep = "#";
        if (!s.isEmpty() && s.at(0).isLetter()) rep = QString(s.at(0).toUpper());
        out.replace(m.capturedStart(), m.capturedLength(), rep);
    }

    // Evaluate $upper(...) and $lower(...)
    static const QRegularExpression upRe("\\$upper\\(([^)]*)\\)", QRegularExpression::CaseInsensitiveOption);
    while (true) {
        const auto m = upRe.match(out);
        if (!m.hasMatch()) break;
        out.replace(m.capturedStart(), m.capturedLength(), m.captured(1).toUpper());
    }
    static const QRegularExpression lowRe("\\$lower\\(([^)]*)\\)", QRegularExpression::CaseInsensitiveOption);
    while (true) {
        const auto m = lowRe.match(out);
        if (!m.hasMatch()) break;
        out.replace(m.capturedStart(), m.capturedLength(), m.captured(1).toLower());
    }

    // Evaluate $ifempty(val, fallback)
    static const QRegularExpression ieRe("\\$ifempty\\(([^,)]*),([^)]*)\\)", QRegularExpression::CaseInsensitiveOption);
    while (true) {
        const auto m = ieRe.match(out);
        if (!m.hasMatch()) break;
        const QString val = m.captured(1).trimmed();
        const QString fb = m.captured(2).trimmed();
        out.replace(m.capturedStart(), m.capturedLength(), val.isEmpty() ? fb : val);
    }

    return out.trimmed();
}

QString CustomTagsManager::serializeCustomTags(const QMap<QString, QString>& map) {
    if (map.isEmpty()) return {};
    QJsonObject obj;
    for (auto it = map.begin(); it != map.end(); ++it) {
        if (!it.key().trimmed().isEmpty() && !it.value().trimmed().isEmpty()) {
            obj.insert(it.key().trimmed(), it.value().trimmed());
        }
    }
    if (obj.isEmpty()) return {};
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

QMap<QString, QString> CustomTagsManager::deserializeCustomTags(const QString& json) {
    QMap<QString, QString> out;
    if (json.trimmed().isEmpty()) return out;
    const QJsonObject obj = QJsonDocument::fromJson(json.toUtf8()).object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        out.insert(it.key(), it.value().toString());
    }
    return out;
}

} // namespace honeycomb
