#pragma once

#include "core/Collection.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QStringList>
#include <QVBoxLayout>
#include <QVector>

namespace honeycomb {

class RuleBuilderDialog : public QDialog {
    Q_OBJECT
public:
    explicit RuleBuilderDialog(const Collection& initial,
                               const Database* db = nullptr,
                               QWidget* parent = nullptr,
                               const QStringList& existingFolders = QStringList());

    Collection resultCollection() const;

private:
    struct RuleRowWidget {
        QWidget* container = nullptr;
        QComboBox* fieldCombo = nullptr;
        QComboBox* opCombo = nullptr;
        QComboBox* valueCombo = nullptr;
    };

    struct SubGroupWidget {
        QWidget* container = nullptr;
        QComboBox* logicCombo = nullptr;
        QVBoxLayout* rowsLayout = nullptr;
        QVector<RuleRowWidget> rows;
    };

    void addRuleRow(QVBoxLayout* targetLayout, QVector<RuleRowWidget>& targetRows, const RuleCondition& cond);
    void addSubGroup(const RuleGroup& sub);
    void updateOperatorsForRow(RuleRowWidget& row, FilterOp preferredOp);
    void populateValuesForRow(RuleRowWidget& row, FilterField field, const QString& currentText);
    void updateIconPreview();

    Collection m_base;
    const Database* m_db = nullptr;
    mutable QHash<int, QStringList> m_fieldValuesCache;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_typeCombo = nullptr;
    QComboBox* m_folderCombo = nullptr;
    QLabel* m_iconPreview = nullptr;
    QString m_iconPath;
    QComboBox* m_logicCombo = nullptr;
    QComboBox* m_viewModeCombo = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QSpinBox* m_artSizeSpin = nullptr;
    QCheckBox* m_colBrowserCheck = nullptr;
    QCheckBox* m_groupByFolderCheck = nullptr;
    QSpinBox* m_limitSpin = nullptr;
    QSpinBox* m_limitMinutesSpin = nullptr;
    QSpinBox* m_limitMbSpin = nullptr;
    QComboBox* m_limitOrderCombo = nullptr;
    QVBoxLayout* m_rulesLayout = nullptr;
    QVector<RuleRowWidget> m_rows;
    QVector<SubGroupWidget> m_subGroups;
};

} // namespace honeycomb
