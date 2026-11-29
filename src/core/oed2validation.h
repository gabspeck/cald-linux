#pragma once

#include <QJsonObject>

#include <functional>

namespace cald {

class Oed2Data;

/*
 * Decodes every block of `data` and checks the text: the chain of word
 * numbers, each block's code and records, and that SGML tags open and close
 * in order across the whole stream. Counts blocks, words, entries (<e>),
 * entity occurrences and the entities the table does not map. A failing
 * block is reported with its index, file offset and reason, and the others
 * are still checked. `progress` gets (blocks done, block count).
 *
 * Report keys: ok, source, blocks, readable_blocks, words, decoded_bytes,
 * entries, full_blocks (bitstream fills the block), entity_occurrences,
 * entity_names, unmapped_entities {name: count}, unmapped_occurrences,
 * tag_errors [{block, word, message}], errors [{block, offset, message}],
 * truncation (when the file is short).
 */
QJsonObject validateOed2(const Oed2Data &data, const std::function<void(qsizetype, qsizetype)> &progress = {});

}
