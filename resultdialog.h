#ifndef RESULTDIALOG_H
#define RESULTDIALOG_H

#include <QDialog>
#include <QTableWidget>
#include <QPushButton>
#include <QMenu>
#include "duplicategroup.h"

class ResultDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ResultDialog(const DuplicateGroup &group, QWidget *parent = nullptr);

signals:
    void aboutToClose();

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;

private slots:
    void onItemDoubleClicked(int row, int column);
    void onTableContextMenu(const QPoint &pos);
    void copySelectedCells();

private:
    void setupUI();
    void populateTable();
    void openFileInExplorer(const QString &filePath);
    void checkFileExistence();
    void updateDialogSize();

    QTableWidget *m_table;
    QPushButton *m_closeBtn;
    DuplicateGroup m_group;
    QMenu *m_contextMenu;
};

#endif // RESULTDIALOG_H
