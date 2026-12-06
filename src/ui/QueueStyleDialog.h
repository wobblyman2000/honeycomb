#pragma once

#include "core/Track.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStyledItemDelegate>

namespace honeycomb {

struct QueueDisplayConfig {
    QString line1Template = "%track%. %title%";
    QString line2Template = "%artist% — %album%";
    QString line3Template = "";
    QString rightTemplate = "%duration%";

    QString line1Color = "#eef1fa";
    QString line2Color = "#f5a623";
    QString line3Color = "#8c92a4";
    QString rightColor = "#9aa0b4";
    QString playingColor = "#f5a623";

    int line1FontPt = 10;
    int line2FontPt = 9;
    int line3FontPt = 8;
    bool line1Bold = true;
    bool line2Bold = false;
    bool line2Italic = false;

    bool showArtwork = true;
    int artworkSizePx = 40;
    int rowPaddingPx = 6;
    bool showPlayingBadge = true;
    bool alternatingRows = true;

    static QueueDisplayConfig load();
    void save() const;
    static QString formatTemplate(const QString& tpl, const Track& t, int queueIdx);
};

enum QueueItemRoles {
    QueueLine1Role = Qt::UserRole + 10,
    QueueLine2Role,
    QueueLine3Role,
    QueueRightRole,
    QueueIsPlayingRole
};

class QueueItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit QueueItemDelegate(const QueueDisplayConfig* cfg, QObject* parent = nullptr);

    void setConfig(const QueueDisplayConfig* cfg) { m_cfg = cfg; }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    const QueueDisplayConfig* m_cfg = nullptr;
};

class QueueStyleDialog : public QDialog {
    Q_OBJECT
public:
    explicit QueueStyleDialog(const QueueDisplayConfig& current, QWidget* parent = nullptr);

    QueueDisplayConfig config() const { return m_cfg; }

signals:
    void configChangedLive(const QueueDisplayConfig& cfg);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void loadIntoWidgets(const QueueDisplayConfig& c);
    void readFromWidgets();
    void applyPreset(int presetIdx);
    void refreshPreview();
    void updateColorButton(QPushButton* btn, const QString& hex);

    QueueDisplayConfig m_cfg;
    QueueDisplayConfig m_original;
    bool m_loading = false;

    QComboBox* m_presetCombo = nullptr;
    QLineEdit* m_line1Edit = nullptr;
    QLineEdit* m_line2Edit = nullptr;
    QLineEdit* m_line3Edit = nullptr;
    QLineEdit* m_rightEdit = nullptr;
    QLineEdit* m_lastFocusedEdit = nullptr;

    QPushButton* m_line1ColorBtn = nullptr;
    QPushButton* m_line2ColorBtn = nullptr;
    QPushButton* m_line3ColorBtn = nullptr;
    QPushButton* m_rightColorBtn = nullptr;
    QPushButton* m_playingColorBtn = nullptr;

    QSpinBox* m_line1PtSpin = nullptr;
    QSpinBox* m_line2PtSpin = nullptr;
    QSpinBox* m_line3PtSpin = nullptr;
    QCheckBox* m_line1BoldChk = nullptr;
    QCheckBox* m_line2BoldChk = nullptr;
    QCheckBox* m_line2ItalicChk = nullptr;

    QCheckBox* m_showArtChk = nullptr;
    QSlider* m_artSizeSlider = nullptr;
    QSlider* m_padSlider = nullptr;
    QCheckBox* m_playingBadgeChk = nullptr;
    QCheckBox* m_altRowsChk = nullptr;

    QListWidget* m_previewList = nullptr;
    QueueItemDelegate* m_previewDelegate = nullptr;
};

} // namespace honeycomb
