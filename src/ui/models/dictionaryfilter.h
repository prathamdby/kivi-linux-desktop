#pragma once

#include "core/types.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace kivi::ui {

// Which dictionary terms a query, category and order keep, and how two strings compare.
class DictionaryFilter {
public:
    enum class Category {
        People,
        Entities,
        Shorthand,
        Specialist,
        Places,
        Contact,
        Other
    };

    enum class Order {
        Recent,
        Alphabetical,
        Frequent,
        Taught,
        Learned
    };

    enum class Origin {
        None,
        Taught,
        Learned
    };

    struct Term {
        QString id;
        QString term;
        QString note;
        QStringList forms;
        QList<Category> categories;
        Origin origin = Origin::None;
        int usage = 0;
        QDateTime addedAt;
        bool readOnly = false;
        bool imported = false;
    };

    struct Kept {
        QList<Term> rows;
        int all = 0;
        int counts[7] = {};

        int count(Category category) const { return counts[static_cast<int>(category)]; }
    };

    // Case, nonspacing marks and width are ignored. A digit run is not a number here.
    int compare(const QString &left, const QString &right) const;
    // The text is kept as given. A whitespace-only form is dropped. The current culture's case fold drops a repeat.
    QStringList heardForms(const QStringList &forms) const;
    Kept keep(const QList<Term> &terms, const QString &query, const QList<Category> &categories, Order order,
              bool metadataAvailable = true) const;

    // Other is dropped while another category remains, and is the only category when none remain.
    static QList<Category> normalized(const QList<Category> &raw);
    static std::optional<Category> categoryFromWire(const QString &wire);
    static Message label(Category category);
    static Message about(Category category);

    static Message title(Order order);
    static bool needsMetadata(Order order);
    // Recent stands in for an order that needs metadata while there is none. The chosen one returns with it.
    static Order effectiveOrder(Order chosen, bool metadataAvailable);
};

} // namespace kivi::ui
