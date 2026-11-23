#pragma once

#include "core/CustomTagsManager.h"

#include <QDialog>
#include <QTableWidget>

namespace honeycomb {

class CustomTagsDialog : public QDialog {
    Q_OBJECT
public:
    explicit CustomTagsDialog(QWidget* parent = nullptr);

private:
    void saveAndAccept();

    QTableWidget* m_customTable = nullptr;
    QTableWidget* m_virtualTable = nullptr;
};

} // namespace honeycomb
