#pragma once

#include "core/AppPreferences.h"
#include <QLabel>
#include <QTimer>

class OperationMessageLabel final : public QLabel {
public:
    explicit OperationMessageLabel(QWidget* parent = nullptr);
    void showMessage(const QString& prefix, const QString& message, const QStringList& groups,
                     const QVector<labelqt::core::LabelGroupStyle>& styles);

private:
    QTimer m_timeout;
};
