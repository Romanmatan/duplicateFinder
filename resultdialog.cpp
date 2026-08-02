#include "resultdialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QMenu>
#include <QAction>
#include <QClipboard>
#include <QApplication>
#include <QDesktopServices>
#include <QUrl>
#include <QProcess>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QCloseEvent>
#include <QEvent>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

ResultDialog::ResultDialog(const DuplicateGroup &group, QWidget *parent)
    : QDialog(parent), m_group(group), m_contextMenu(nullptr)
{
    setupUI();
    populateTable();
    updateDialogSize();
    setWindowTitle(tr("Duplicates of \"%1\" (%2 files, %3 bytes each)")
                   .arg(group.fileName())
                   .arg(group.duplicateCount())
                   .arg(group.size()));
}

void ResultDialog::setupUI()
{
    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({tr("File Path"), tr("Size (Bytes)"), tr("Created"), tr("Open")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setSortingEnabled(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    m_table->horizontalHeader()->resizeSection(0, 500);
    m_table->horizontalHeader()->resizeSection(1, 120);
    m_table->horizontalHeader()->resizeSection(2, 160);
    m_table->horizontalHeader()->resizeSection(3, 60);
    m_table->verticalHeader()->setVisible(false);
    m_table->setAlternatingRowColors(true);

    m_closeBtn = new QPushButton(tr("Close"), this);

    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->addStretch();
    btnLayout->addWidget(m_closeBtn);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_table);
    layout->addLayout(btnLayout);
    setLayout(layout);

    connect(m_table, &QTableWidget::cellDoubleClicked, this, &ResultDialog::onItemDoubleClicked);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::close);

    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QTableWidget::customContextMenuRequested, this, &ResultDialog::onTableContextMenu);
}

void ResultDialog::populateTable()
{
    m_table->setSortingEnabled(false);
    m_table->clearContents();

    QList<DuplicateFile> files = m_group.files();
    m_table->setRowCount(files.size());

    for (int row = 0; row < files.size(); ++row) {
        const DuplicateFile &df = files[row];

        QTableWidgetItem *pathItem = new QTableWidgetItem(df.filePath);
        pathItem->setData(Qt::UserRole, df.filePath);

        QTableWidgetItem *sizeItem = new QTableWidgetItem(QString::number(df.size));
        sizeItem->setData(Qt::UserRole, df.size);
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

        QTableWidgetItem *dateItem = new QTableWidgetItem(df.creationDate.toString("yyyy-MM-dd hh:mm:ss"));

        m_table->setItem(row, 0, pathItem);
        m_table->setItem(row, 1, sizeItem);
        m_table->setItem(row, 2, dateItem);

        QPushButton *openBtn = new QPushButton(tr("\xF0\x9F\x93\x82"), this);
        openBtn->setToolTip(tr("Open containing directory"));
        openBtn->setFixedWidth(50);
        connect(openBtn, &QPushButton::clicked, this, [this, row]() {
            if (row >= 0 && row < m_group.files().size()) {
                openFileInExplorer(m_group.files()[row].filePath);
            }
        });
        m_table->setCellWidget(row, 3, openBtn);
    }

    m_table->resizeRowsToContents();
    checkFileExistence();

    m_table->setSortingEnabled(true);
    m_table->sortByColumn(2, Qt::AscendingOrder);
}

void ResultDialog::onItemDoubleClicked(int row, int column)
{
    Q_UNUSED(column)
    QList<DuplicateFile> files = m_group.files();
    if (row < 0 || row >= files.size()) return;
    openFileInExplorer(files[row].filePath);
}

void ResultDialog::openFileInExplorer(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) {
        QMessageBox::warning(this, tr("File Deleted"), tr("File was deleted!"));
        return;
    }

#ifdef Q_OS_WIN
    QString path = QDir::toNativeSeparators(filePath);
    std::wstring params = L"/select,\"" + path.toStdWString() + L"\"";
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"open";
    sei.lpFile = L"explorer.exe";
    sei.lpParameters = params.c_str();
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);
#elif defined(Q_OS_LINUX)
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(filePath).absolutePath()));
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(filePath).absolutePath()));
#endif
}

void ResultDialog::checkFileExistence()
{
    QSettings s(QCoreApplication::applicationDirPath() + "/settings.ini", QSettings::IniFormat);
    QString theme = s.value("theme/mode", "dark").toString();
    QColor missingBg = (theme == "dark") ? QColor(60, 160, 60) : QColor(140, 210, 140);

    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem *pathItem = m_table->item(row, 0);
        if (!pathItem) continue;

        QString filePath = pathItem->data(Qt::UserRole).toString();
        bool exists = QFileInfo::exists(filePath);

        for (int col = 0; col < m_table->columnCount(); ++col) {
            QTableWidgetItem *item = m_table->item(row, col);
            if (item) {
                item->setBackground(exists ? QBrush() : QBrush(missingBg));
            }
        }
    }
    m_table->viewport()->update();
}

void ResultDialog::updateDialogSize()
{
    int tableHeight = m_table->horizontalHeader()->height();
    for (int i = 0; i < m_table->rowCount(); ++i) {
        tableHeight += m_table->rowHeight(i);
    }

    int tableWidth = 0;
    for (int col = 0; col < m_table->columnCount(); ++col) {
        tableWidth += m_table->columnWidth(col);
    }
    tableWidth += m_table->verticalHeader()->width();
    tableWidth += m_table->frameWidth() * 2;

    QMargins m = layout()->contentsMargins();
    int btnHeight = m_closeBtn->sizeHint().height();
    int dialogW = tableWidth + m.left() + m.right();
    int dialogH = tableHeight + m.top() + m.bottom() + btnHeight + layout()->spacing() * 2 + 10;

    resize(dialogW, dialogH);
    setMinimumSize(dialogW, dialogH);
}

void ResultDialog::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowActivate) {
        checkFileExistence();
    }
    QDialog::changeEvent(event);
}

void ResultDialog::closeEvent(QCloseEvent *event)
{
    checkFileExistence();
    emit aboutToClose();
    event->accept();
}

void ResultDialog::onTableContextMenu(const QPoint &pos)
{
    QMenu menu(this);
    QAction *copyAction = menu.addAction(tr("Copy"));
    connect(copyAction, &QAction::triggered, this, &ResultDialog::copySelectedCells);
    menu.exec(m_table->mapToGlobal(pos));
}

void ResultDialog::copySelectedCells()
{
    QModelIndexList selected = m_table->selectionModel()->selectedIndexes();
    if (selected.isEmpty()) return;

    QStringList rows;
    QMap<int, QStringList> rowMap;
    for (const QModelIndex &index : selected) {
        QTableWidgetItem *item = m_table->item(index.row(), index.column());
        if (item) {
            rowMap[index.row()].append(item->text());
        }
    }
    for (auto it = rowMap.begin(); it != rowMap.end(); ++it) {
        rows.append(it.value().join("\t"));
    }

    QApplication::clipboard()->setText(rows.join("\n"));
}
