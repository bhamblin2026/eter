// Kiegészítés egy több műfajt tartalmazó mezőben: mindig az utolsó, éppen írt műfajhoz ajánl.
#pragma once
#include <QCompleter>
#include <QLineEdit>

class GenreCompleter : public QCompleter {
public:
    GenreCompleter(const QStringList &genres, QLineEdit *edit) : QCompleter(genres, edit), edit_(edit) { setCaseSensitivity(Qt::CaseInsensitive); }

protected:
    static int lastStart(const QString &t)
    {
        int i = int(t.size());
        while (i > 0 && !QStringLiteral(",;/|").contains(t[i - 1])) --i;
        while (i < t.size() && t[i].isSpace()) ++i;
        return i;
    }
    QStringList splitPath(const QString &path) const override { return {path.mid(lastStart(path))}; }
    QString pathFromIndex(const QModelIndex &ix) const override
    {
        const QString t = edit_->text();
        return t.left(lastStart(t)) + QCompleter::pathFromIndex(ix);
    }

private:
    QLineEdit *edit_;
};
