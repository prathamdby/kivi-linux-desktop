#include "desktop/snapshot.h"

#include "core/timings.h"

#include <QElapsedTimer>

#include <algorithm>
#include <numeric>

namespace kivi::desktop {

using namespace Qt::StringLiterals;

namespace {

int rank(const QString &mime) {
    static const QStringList first{u"text/plain;charset=utf-8"_s, u"UTF8_STRING"_s, u"text/plain"_s, u"STRING"_s,
                                   u"TEXT"_s,                     u"image/png"_s};
    const qsizetype at = first.indexOf(mime);
    return int(at < 0 ? first.size() : at);
}

} // namespace

ClipboardContent readFormats(const QStringList &mimes, const FormatReader &read) {
    QList<int> order(mimes.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rank(mimes.at(a)) < rank(mimes.at(b)); });

    QList<std::optional<QByteArray>> got(mimes.size());
    qsizetype total = 0;
    QElapsedTimer spent;
    spent.start();
    for (const int index : std::as_const(order)) {
        if (spent.elapsed() >= Kivi::kTimings.desktop.clipboardSave)
            break;
        std::optional<QByteArray> data = read(mimes.at(index));
        if (!data || data->size() > kMaxFormatBytes || total + data->size() > kMaxClipboardBytes)
            continue;
        total += data->size();
        got[index] = std::move(data);
    }

    ClipboardContent content;
    content.complete = true;
    for (int index = 0; index < mimes.size(); ++index) {
        if (got.at(index))
            content.formats.append({mimes.at(index), *got.at(index)});
        else
            content.complete = false;
    }
    return content;
}

} // namespace kivi::desktop
