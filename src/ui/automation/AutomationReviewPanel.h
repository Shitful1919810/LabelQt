#pragma once

#include "services/automation/AutomationReview.h"

#include <QAbstractTableModel>
#include <QDockWidget>

class QLabel;
class QPushButton;
class QTableView;
class QTextBrowser;

class AutomationReviewModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    using QAbstractTableModel::QAbstractTableModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    void reset(labelqt::services::AutomationReview review);
    void checkAll(bool checked);
    const auto& review() const
    {
        return m_review;
    }
    QVector<labelqt::services::LabelChange> checked() const;
    int checkedCount() const
    {
        return m_count;
    }
    QString detail(int row) const;

private:
    labelqt::services::AutomationReview m_review;
    QVector<bool> m_checked;
    int m_count{0};
};

class AutomationReviewPanel final : public QDockWidget {
    Q_OBJECT
public:
    explicit AutomationReviewPanel(QWidget* parent);
    ~AutomationReviewPanel() override;
    void present(const QString& name, labelqt::services::AutomationReview review);
    void clear();
    void failed(const QString& message);
    bool confirmGlobalChanges();
    const auto& review() const
    {
        return m_model.review();
    }
    auto checked() const
    {
        return m_model.checked();
    }

signals:
    void applyRequested();
    void discardRequested();
    void locateRequested(int row);

private:
    void updateActions();
    AutomationReviewModel m_model;
    QTableView* m_table;
    QLabel* m_summary;
    QTextBrowser* m_detail;
    QPushButton* m_apply;
    QPushButton* m_toggle;
    QPushButton* m_discard;
    QString m_error;
};
