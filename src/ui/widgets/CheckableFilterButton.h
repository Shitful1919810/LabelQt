#pragma once

#include <QSet>
#include <QString>
#include <QToolButton>
#include <QVector>

struct CheckableFilterOption {
    QString key;
    QString text;
    QIcon icon{};
};

class CheckableFilterButton : public QToolButton {
    Q_OBJECT

public:
    explicit CheckableFilterButton(QWidget* parent = nullptr);

    void setTexts(QString allText, QString noneText, QString countText);
    void setOptions(QVector<CheckableFilterOption> options);
    QSet<QString> selectedKeys() const;
    QStringList selectedTexts() const;
    bool isAllSelected() const;
    void selectAll();

signals:
    void selectionChanged();

protected:
    void setSelectedKeys(QSet<QString> keys);
    virtual QString selectionCountText(int count) const;

private:
    void rebuildMenu();
    void refreshMenuChecks();
    void notifySelectionChanged();
    void clearSelection();
    void updateButtonText();

    QVector<CheckableFilterOption> m_options;
    QSet<QString> m_selectedKeys;
    QString m_allText;
    QString m_noneText;
    QString m_countText;
};
