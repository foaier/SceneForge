#pragma once

#include <QAbstractListModel>
#include <QVariantList>

namespace sceneforge::documents {

class ImportReviewModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY reviewChanged)
public:
    explicit ImportReviewModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE QVariantMap block(int index) const;
    Q_INVOKABLE bool edit(int index, const QString& type, const QString& text, bool included);
    Q_INVOKABLE void review(int index, bool reviewed);
    Q_INVOKABLE void reviewAll();
    Q_INVOKABLE bool split(int index, int cursor);
    Q_INVOKABLE bool mergeNext(int index);
    Q_INVOKABLE QVariantMap structureSuggestions() const;
    Q_INVOKABLE bool applyStructureSuggestions(const QVariantMap& preview, const QVariantList& rows);
    bool assignEpisode(int index, const QString& episodeId, bool following);
    void setBlocks(const QVariantList& blocks);
    const QVariantList& blocks() const { return m_blocks; }
    bool ready() const;
signals:
    void reviewChanged();
private:
    void changed(int row);
    QVariantList m_blocks;
    quint64 m_revision = 0;
};

} // 命名空间 sceneforge::documents
