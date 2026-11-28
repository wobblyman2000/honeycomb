#include "HighlightRulesDialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

namespace honeycomb {

QVector<HighlightRule> HighlightRulesDialog::loadRules() {
    QSettings s("Honeycomb", "Honeycomb");
    const QByteArray raw = s.value("ui/highlightRulesJson").toByteArray();
    if (!raw.isEmpty()) {
        const QJsonArray arr = QJsonDocument::fromJson(raw).array();
        QVector<HighlightRule> out;
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            HighlightRule r;
            r.enabled = o.value("enabled").toBool(true);
            r.name = o.value("name").toString();
            r.field = o.value("field").toString("rating");
            r.op = o.value("op").toString(">=");
            r.value = o.value("value").toString();
            const QString tc = o.value("textColor").toString();
            if (!tc.isEmpty()) r.textColor = QColor(tc);
            const QString bc = o.value("bgColor").toString();
            if (!bc.isEmpty()) r.bgColor = QColor(bc);
            out.append(r);
        }
        return out;
    }

    // Sensible MusicBee-inspired defaults
    return {
        {true,  "5★ Favorites",         "rating",  ">=",       "5",    QColor("#f5c542"), QColor(245, 197, 66, 22)},
        {true,  "Lossless (FLAC)",      "format",  "contains", "flac", QColor("#56d6e0"), QColor()},
        {false, "Missing Cover Art",    "artwork", "missing",  "",     QColor("#ff9e64"), QColor(255, 158, 100, 18)},
        {false, "High Energy (≥130 BPM)","bpm",    ">=",       "130",  QColor("#c792ea"), QColor()},
    };
}

void HighlightRulesDialog::saveRules(const QVector<HighlightRule>& rules) {
    QJsonArray arr;
    for (const auto& r : rules) {
        QJsonObject o;
        o["enabled"] = r.enabled;
        o["name"] = r.name;
        o["field"] = r.field;
        o["op"] = r.op;
        o["value"] = r.value;
        o["textColor"] = r.textColor.isValid() ? r.textColor.name(QColor::HexArgb) : QString();
        o["bgColor"] = r.bgColor.isValid() ? r.bgColor.name(QColor::HexArgb) : QString();
        arr.append(o);
    }
    QSettings("Honeycomb", "Honeycomb").setValue(
        "ui/highlightRulesJson", QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

bool HighlightRulesDialog::matchesRule(const HighlightRule& r, const Track& t) {
    if (!r.enabled) return false;
    const QString f = r.field.toLower();
    const QString op = r.op.toLower();
    const QString val = r.value.trimmed();

    auto cmpNum = [&](double actual, double target) -> bool {
        if (op == ">=") return actual >= target;
        if (op == "<=") return actual <= target;
        if (op == "==") return qAbs(actual - target) < 0.01;
        return false;
    };

    if (f == "rating") {
        // Track::rating is 0..10 (half-stars), user enters 0..5 stars
        return cmpNum(t.rating / 2.0, val.toDouble());
    }
    if (f == "bitrate") {
        return cmpNum(static_cast<double>(t.bitrate), val.toDouble());
    }
    if (f == "year") {
        return cmpNum(static_cast<double>(t.year), val.toDouble());
    }
    if (f == "playcount") {
        return cmpNum(static_cast<double>(t.playCount), val.toDouble());
    }
    if (f == "bpm") {
        return cmpNum(static_cast<double>(t.bpm), val.toDouble());
    }
    if (f == "artwork") {
        return (op == "missing") ? t.artHash.isEmpty() : !t.artHash.isEmpty();
    }
    if (f == "format") {
        if (op == "==") return t.format.compare(val, Qt::CaseInsensitive) == 0;
        return t.format.contains(val, Qt::CaseInsensitive);
    }
    if (f == "genre") {
        if (op == "==") return t.genre.compare(val, Qt::CaseInsensitive) == 0;
        return t.genre.contains(val, Qt::CaseInsensitive);
    }
    return false;
}

bool HighlightRulesDialog::evaluateTrack(const QVector<HighlightRule>& rules,
                                         const Track& t,
                                         QColor& outText,
                                         QColor& outBg) {
    for (const auto& r : rules) {
        if (matchesRule(r, t)) {
            outText = r.textColor;
            outBg = r.bgColor;
            return true;
        }
    }
    return false;
}

HighlightRulesDialog::HighlightRulesDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Track Highlighting Rules");
    resize(820, 440);
    m_rules = loadRules();

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* desc = new QLabel(
        "Color-code tracks in the Tracks Table automatically based on rating, format, BPM, bitrate, genre, or missing artwork. "
        "Rules are evaluated top-to-bottom (first match wins).",
        this);
    desc->setWordWrap(true);
    root->addWidget(desc);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({"On", "Rule Name", "Field", "Operator", "Value", "Text Color", "Row Tint"});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    root->addWidget(m_table, 1);

    auto* btns = new QHBoxLayout();
    auto* addBtn = new QPushButton("+ Add Rule", this);
    auto* delBtn = new QPushButton("Delete Selected", this);
    auto* okBtn = new QPushButton("Save & Apply", this);
    auto* cancelBtn = new QPushButton("Cancel", this);
    btns->addWidget(addBtn);
    btns->addWidget(delBtn);
    btns->addStretch(1);
    btns->addWidget(okBtn);
    btns->addWidget(cancelBtn);
    root->addLayout(btns);

    rebuildTable();

    connect(addBtn, &QPushButton::clicked, this, &HighlightRulesDialog::addRule);
    connect(delBtn, &QPushButton::clicked, this, &HighlightRulesDialog::deleteSelected);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(okBtn, &QPushButton::clicked, this, [this]() {
        saveRules(m_rules);
        accept();
    });
}

void HighlightRulesDialog::rebuildTable() {
    m_table->setRowCount(m_rules.size());
    static const QStringList fields = {"rating", "format", "bitrate", "genre", "year", "playCount", "bpm", "artwork"};
    static const QStringList ops = {">=", "<=", "==", "contains", "missing"};

    for (int i = 0; i < m_rules.size(); ++i) {
        auto* chk = new QCheckBox(m_table);
        chk->setChecked(m_rules[i].enabled);
        connect(chk, &QCheckBox::toggled, this, [this, i](bool on) {
            if (i < m_rules.size()) m_rules[i].enabled = on;
        });
        m_table->setCellWidget(i, 0, chk);

        auto* nameEdit = new QLineEdit(m_rules[i].name, m_table);
        connect(nameEdit, &QLineEdit::textChanged, this, [this, i](const QString& s) {
            if (i < m_rules.size()) m_rules[i].name = s;
        });
        m_table->setCellWidget(i, 1, nameEdit);

        auto* fieldCombo = new QComboBox(m_table);
        fieldCombo->addItems(fields);
        fieldCombo->setCurrentText(m_rules[i].field);
        connect(fieldCombo, &QComboBox::currentTextChanged, this, [this, i](const QString& s) {
            if (i < m_rules.size()) m_rules[i].field = s;
        });
        m_table->setCellWidget(i, 2, fieldCombo);

        auto* opCombo = new QComboBox(m_table);
        opCombo->addItems(ops);
        opCombo->setCurrentText(m_rules[i].op);
        connect(opCombo, &QComboBox::currentTextChanged, this, [this, i](const QString& s) {
            if (i < m_rules.size()) m_rules[i].op = s;
        });
        m_table->setCellWidget(i, 3, opCombo);

        auto* valEdit = new QLineEdit(m_rules[i].value, m_table);
        connect(valEdit, &QLineEdit::textChanged, this, [this, i](const QString& s) {
            if (i < m_rules.size()) m_rules[i].value = s;
        });
        m_table->setCellWidget(i, 4, valEdit);

        auto* txtBtn = new QPushButton(m_rules[i].textColor.isValid() ? m_rules[i].textColor.name() : "Default", m_table);
        if (m_rules[i].textColor.isValid()) {
            txtBtn->setStyleSheet(QString("color: %1; font-weight: 600;").arg(m_rules[i].textColor.name()));
        }
        connect(txtBtn, &QPushButton::clicked, this, [this, i]() { pickColor(i, false); });
        m_table->setCellWidget(i, 5, txtBtn);

        auto* bgBtn = new QPushButton(m_rules[i].bgColor.isValid() ? m_rules[i].bgColor.name() : "None", m_table);
        if (m_rules[i].bgColor.isValid()) {
            bgBtn->setStyleSheet(QString("background: %1;").arg(m_rules[i].bgColor.name()));
        }
        connect(bgBtn, &QPushButton::clicked, this, [this, i]() { pickColor(i, true); });
        m_table->setCellWidget(i, 6, bgBtn);
    }
}

void HighlightRulesDialog::addRule() {
    m_rules.append({true, "New Rule", "rating", ">=", "4", QColor("#f5a623"), QColor()});
    rebuildTable();
}

void HighlightRulesDialog::deleteSelected() {
    const int row = m_table->currentRow();
    if (row >= 0 && row < m_rules.size()) {
        m_rules.removeAt(row);
        rebuildTable();
    }
}

void HighlightRulesDialog::pickColor(int row, bool isBg) {
    if (row < 0 || row >= m_rules.size()) return;
    QColor cur = isBg ? m_rules[row].bgColor : m_rules[row].textColor;
    QColor chosen = QColorDialog::getColor(
        cur.isValid() ? cur : QColor("#f5a623"),
        this,
        isBg ? "Choose Row Background Tint" : "Choose Text Color",
        QColorDialog::ShowAlphaChannel);
    if (!chosen.isValid()) return;
    if (isBg) {
        if (chosen.alpha() > 80) chosen.setAlpha(45);
        m_rules[row].bgColor = chosen;
    } else {
        m_rules[row].textColor = chosen;
    }
    rebuildTable();
}

} // namespace honeycomb
