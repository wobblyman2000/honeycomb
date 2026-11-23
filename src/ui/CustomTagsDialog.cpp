#include "CustomTagsDialog.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace honeycomb {

CustomTagsDialog::CustomTagsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Custom Tags & Virtual Tags");
    resize(740, 480);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* tabs = new QTabWidget(this);

    // --- TAB 1: CUSTOM TAGS ---
    auto* customTab = new QWidget(tabs);
    auto* customLay = new QVBoxLayout(customTab);
    auto* cInfo = new QLabel(
        "Define up to 16 custom metadata fields (e.g. <b>Occasion</b>, <b>Style</b>, <b>Label</b>, <b>Country</b>). "
        "Custom tags can be assigned to tracks/albums and browsed visually in the <b>Thumbnail Browser</b>.",
        customTab);
    cInfo->setWordWrap(true);
    cInfo->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    customLay->addWidget(cInfo);

    m_customTable = new QTableWidget(0, 2, customTab);
    m_customTable->setHorizontalHeaderLabels({"Display Name", "File Tag Key (ID3 / Vorbis)"});
    m_customTable->verticalHeader()->setVisible(false);
    m_customTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_customTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    customLay->addWidget(m_customTable, 1);

    const auto cDefs = CustomTagsManager::loadCustomTags();
    for (const auto& d : cDefs) {
        const int r = m_customTable->rowCount();
        m_customTable->insertRow(r);
        m_customTable->setItem(r, 0, new QTableWidgetItem(d.name));
        m_customTable->setItem(r, 1, new QTableWidgetItem(d.fileTagKey));
    }

    auto* cBtnRow = new QHBoxLayout();
    auto* addCustomBtn = new QPushButton("+ Add Custom Tag", customTab);
    auto* remCustomBtn = new QPushButton("Remove Selected", customTab);
    cBtnRow->addWidget(addCustomBtn);
    cBtnRow->addWidget(remCustomBtn);
    cBtnRow->addStretch();
    customLay->addLayout(cBtnRow);

    connect(addCustomBtn, &QPushButton::clicked, this, [this]() {
        if (m_customTable->rowCount() >= 16) return;
        const int r = m_customTable->rowCount();
        m_customTable->insertRow(r);
        m_customTable->setItem(r, 0, new QTableWidgetItem(QString("Custom %1").arg(r + 1)));
        m_customTable->setItem(r, 1, new QTableWidgetItem(QString("CUSTOM_%1").arg(r + 1)));
        m_customTable->setCurrentCell(r, 0);
        m_customTable->editItem(m_customTable->item(r, 0));
    });
    connect(remCustomBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_customTable->currentRow();
        if (r >= 0) m_customTable->removeRow(r);
    });

    tabs->addTab(customTab, "Custom Tags (Stored)");

    // --- TAB 2: VIRTUAL TAGS ---
    auto* virtTab = new QWidget(tabs);
    auto* virtLay = new QVBoxLayout(virtTab);
    auto* vInfo = new QLabel(
        "Virtual Tags are calculated dynamically on-the-fly (never written to files) and appear directly in the <b>Thumbnail Browser</b>.<br>"
        "<b>Tokens:</b> &lt;Album Artist&gt;, &lt;Artist&gt;, &lt;Album&gt;, &lt;Genre&gt;, &lt;Year&gt;, &lt;Format&gt;, &lt;Bitrate&gt;, "
        "&lt;Album Type&gt;, &lt;Mood&gt;, &lt;Rating&gt;, &lt;Custom:Name&gt;<br>"
        "<b>Functions:</b> <code>$decade(&lt;Year&gt;)</code>, <code>$quality(&lt;Format&gt;, &lt;Bitrate&gt;)</code>, "
        "<code>$firstletter(&lt;Album Artist&gt;)</code>, <code>$upper(...)</code>, <code>$lower(...)</code>, <code>$ifempty(val, fallback)</code>",
        virtTab);
    vInfo->setWordWrap(true);
    vInfo->setStyleSheet("color: #9aa0b0; font-size: 12px;");
    virtLay->addWidget(vInfo);

    m_virtualTable = new QTableWidget(0, 2, virtTab);
    m_virtualTable->setHorizontalHeaderLabels({"Virtual Tag Name", "Formula"});
    m_virtualTable->verticalHeader()->setVisible(false);
    m_virtualTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_virtualTable->setColumnWidth(0, 180);
    m_virtualTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    virtLay->addWidget(m_virtualTable, 1);

    const auto vDefs = CustomTagsManager::loadVirtualTags();
    for (const auto& d : vDefs) {
        const int r = m_virtualTable->rowCount();
        m_virtualTable->insertRow(r);
        m_virtualTable->setItem(r, 0, new QTableWidgetItem(d.name));
        m_virtualTable->setItem(r, 1, new QTableWidgetItem(d.formula));
    }

    auto* vBtnRow = new QHBoxLayout();
    auto* addVirtBtn = new QPushButton("+ Add Virtual Tag", virtTab);
    auto* remVirtBtn = new QPushButton("Remove Selected", virtTab);
    vBtnRow->addWidget(addVirtBtn);
    vBtnRow->addWidget(remVirtBtn);
    vBtnRow->addStretch();
    virtLay->addLayout(vBtnRow);

    connect(addVirtBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_virtualTable->rowCount();
        m_virtualTable->insertRow(r);
        m_virtualTable->setItem(r, 0, new QTableWidgetItem("New Virtual Tag"));
        m_virtualTable->setItem(r, 1, new QTableWidgetItem("$decade(<Year>)"));
        m_virtualTable->setCurrentCell(r, 0);
        m_virtualTable->editItem(m_virtualTable->item(r, 0));
    });
    connect(remVirtBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_virtualTable->currentRow();
        if (r >= 0) m_virtualTable->removeRow(r);
    });

    tabs->addTab(virtTab, "Virtual Tags (Dynamic Formulas)");
    root->addWidget(tabs, 1);

    auto* bottomRow = new QHBoxLayout();
    auto* saveBtn = new QPushButton("Save", this);
    saveBtn->setDefault(true);
    auto* cancelBtn = new QPushButton("Cancel", this);
    bottomRow->addStretch();
    bottomRow->addWidget(saveBtn);
    bottomRow->addWidget(cancelBtn);
    root->addLayout(bottomRow);

    connect(saveBtn, &QPushButton::clicked, this, &CustomTagsDialog::saveAndAccept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

void CustomTagsDialog::saveAndAccept() {
    QVector<CustomTagDef> cDefs;
    for (int r = 0; r < m_customTable->rowCount(); ++r) {
        const QString name = m_customTable->item(r, 0) ? m_customTable->item(r, 0)->text().trimmed() : "";
        const QString key = m_customTable->item(r, 1) ? m_customTable->item(r, 1)->text().trimmed() : "";
        if (!name.isEmpty()) cDefs.append({name, key});
    }
    CustomTagsManager::saveCustomTags(cDefs);

    QVector<VirtualTagDef> vDefs;
    for (int r = 0; r < m_virtualTable->rowCount(); ++r) {
        const QString name = m_virtualTable->item(r, 0) ? m_virtualTable->item(r, 0)->text().trimmed() : "";
        const QString formula = m_virtualTable->item(r, 1) ? m_virtualTable->item(r, 1)->text().trimmed() : "";
        if (!name.isEmpty() && !formula.isEmpty()) vDefs.append({name, formula});
    }
    CustomTagsManager::saveVirtualTags(vDefs);
    accept();
}

} // namespace honeycomb
