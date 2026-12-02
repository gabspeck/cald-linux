#pragma once

#include <QByteArray>

// Synthetic OED2 entries for tests, in the disc's markup with invented text;
// no text of the proprietary disc is used.
namespace oed2sample {

// Five entries in the disc's markup: homographs with senses at several
// levels, a quotation, lemmas, a cross-reference entry, Greek, and every
// kind of cross-reference.
inline const QByteArray Entries[] = {
    "<e><hg><hw>alpha</hw> <pr><ph>&lf@</ph></pr>, <ps>n.<hm>1</hm></ps></hg> <etym>f. <xr><x>errand</x></xr>.</etym> "
    "<s4 num=1>First sense with <bl>alpha ray</bl>.</s4><qp><q><qd>1535</qd> <a>Anon.</a> <w>Tales</w> <lc>xliv. 16</lc> "
    "<qt>He walked home &amp. gladly before the Lorde.</qt></q> "
    "<q><qd>1611</qd> <a>Doe</a> <w>Songs</w> <lc>xii. 28</lc> <qt>Let vs goe home, for the night is long.</qt></q> "
    "<q><qd>1612</qd> <a>Doe</a> <w>Songs</w> <lc>xii. 29</lc> <qt>Let vs goe home, for the night is long.</qt></q> "
    "<q><qd>1613</qd> <a>Doe</a> <w>Songs</w> <lc>xii. 30</lc> <qt>Let vs goe home, for the night is long.</qt></q> "
    "<q><qd>1614</qd> <a>Doe</a> <w>Songs</w> <lc>xii. 31</lc> <qt>Let vs goe home, for the night is long.</qt></q> "
    "<q><qd>1829</qd> <a>Roe</a> <w>Letters</w> <lc>i. 153</lc> <qt>The rain fell gladly on the long "
    "road.</qt></q> <q><qd>1859</qd> <a>Poe</a> <w>Notes</w> <lc>87</lc> <qt>The sun was veiled "
    "at intervals.</qt></q></qp><s4 num=2>Second <s6 num=a>sub a</s6> "
    "<s6 st=obs num=b>sub b</s6></s4></e>",
    "<e><hg><hw>alpha</hw>, <ps>v.<hm>2</hm></ps></hg> <s4>Verb sense; see <xr><x>alpha</x> <ps>n.<hm>1</hm></ps> <xs>2</xs> "
    "<xs>b</xs></xr>.</s4></e>",
    "<ve><hg><hw>arrend</hw></hg>, obs. form of <xr><x>errand</x></xr>.</ve>",
    "<e st=obs><hg><hw>encyclop&ae.dia</hw>, <hw>encyclopedia</hw></hg>. <vfl>Also <vd>7</vd> <vf>deputte</vf>.</vfl> "
    "<s1 num=A><s2 num=I><s4 num=1>Greek <gk>l&giacu.qoj</gk> stone; also <il>big book</il>. See <xr><rx>prec.</rx></xr>, "
    "<xr>quot. <xd>1600</xd></xr>, <xr><xi>big book</xi></xr> and <xr><x>nothing</x></xr>.</s4></s2></s1>"
    "<qp><q><qd>1600</qd> <a>Anon.</a> <qt>A great land speculation and land speculations.</qt></q></qp></e>",
    "<e><hg><hw>errand</hw>, <ps>n.</ps></hg> <s4>A message; land and speculations.</s4></e>",
};

inline QByteArray sgml()
{
    QByteArray sgml;
    for (const QByteArray &entry : Entries) {
        sgml += entry;
    }
    return sgml;
}

}
