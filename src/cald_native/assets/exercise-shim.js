/* Compatibility layer for the original CALD3 exercise pages.
 *
 * The pages run the original engine (exercise.js) from cald3.jar. In the
 * original, that engine and the CExercises controller lived in the XUL window
 * around the page; here they live in the page itself, so the pages' calls to
 * top.LoadManager and top.Exercises resolve to this window. The content policy
 * blocks inline handlers, eval and new Function, so this file re-attaches the
 * four inline handlers the pages use and replaces the one eval-based dispatch.
 * (exercises.adapt_engine rewrites the engine's two string timers.)
 */
(function () {
  'use strict';
  const isTop = window === window.top;

  // The engine reported internal problems with alert(); never block the view.
  window.alert = (message) => console.warn('exercise: ' + message);
  window.jsLog = (message) => console.info('exercise: ' + message);

  if (isTop) {
    if (typeof CExercise === 'function') {
      // The question types the supplied pages use. The engine's click, word
      // and sentence dictation, anagram and drag-and-drop types, and its hint
      // and drag donor logics, are not supported: no supplied page uses them.
      const SUPPORTED = new Set(['radioQuestion', 'multiQuestion', 'typeInQuestion', 'selectBoxQuestion']);
      const DROPPED = new Set(['singleDropDonor', 'endlessDropDonor', 'hint']);
      // CExercise.prototype.visit, with a name lookup instead of eval().
      CExercise.prototype.visit = function (nRoot, sLogic, oDoc) {
        const logic = '' + sLogic;
        const name = CExercise.translation[logic];
        if (DROPPED.has(logic) || (name && !SUPPORTED.has(logic))) {
          // Reported (and failed by the exercise-wide test), never half-working.
          console.warn('exercise: unsupported interaction type ' + logic);
          return this;
        }
        if (!name || typeof window[name] !== 'function') return this;
        const question = new window[name]();
        this.aQuestions.push(question);
        return question.init(nRoot, this, oDoc);
      };
    }

    // The CExercises controller of ex_standard.js, minus the XUL window parts,
    // which are native controls now.
    const state = { questions: 1, correct: 0, wrong: 0, unanswered: 1, selected: 0 };
    const picture = { count: 0, original: 0, selected: null, shown: null };
    // Feedback sounds wait here until the native window polls (a navigation
    // to an action URL would abort the page load that triggers it).
    let sounds = [];

    function frameDocument(id) {
      const frame = document.getElementById(id);
      return frame ? frame.contentDocument : null;
    }

    window.Exercises = {
      state() {
        return JSON.stringify(state);
      },
      poll() {
        const result = JSON.stringify(Object.assign({ sounds }, state));
        sounds = [];
        return result;
      },
      displayEvaluation(questions, correct, wrong, unanswered) {
        Object.assign(state, { questions, correct, wrong, unanswered });
      },
      evaluate() {
        if (window.Exercise) window.Exercise.evaluate(this);
        return this.state();
      },
      showAnswers() {
        if (window.Exercise) window.Exercise.showAnswers();
        this.displayEvaluation(1, 0, 0, 1);
        return this.state();
      },
      clear() {
        if (picture.original) {
          const list = frameDocument('pelist');
          if (list) for (const link of list.getElementsByTagName('a')) link.setAttribute('class', 'listlink');
          picture.count = picture.original;
          picture.selected = null;
          state.selected = 0;
          this.showPE(false);
        } else if (window.Exercise) {
          window.Exercise.clear();
        }
        this.displayEvaluation(1, 0, 0, 1);
        return this.state();
      },
      setPictureCount(count) {
        picture.count = picture.original = count;
        this.displayEvaluation(count, 0, 0, count);
      },
      listClick(node) {
        if (node.getAttribute('class') !== 'listlink') return;
        if (picture.selected) picture.selected.setAttribute('class', 'listlink');
        picture.selected = node;
        node.setAttribute('class', 'listlinkselected');
        state.selected = 1;
      },
      PEGuess(id) {
        const node = picture.selected;
        if (!node) return;
        let sound;
        if (node.getAttribute('correct') === String(id)) {
          sound = 'correct';
          state.correct++;
          node.setAttribute('class', 'listlinkhidden');
          picture.selected = null;
          state.selected = 0;
        } else {
          sound = 'wrong';
          state.wrong++;
          picture.count++;
        }
        this.displayEvaluation(picture.count, state.correct, state.wrong, picture.count - (state.correct + state.wrong));
        sounds.push(sound);
      },
      showPE(shown) {
        const map = frameDocument('htmlmap');
        if (!map) return;
        if (picture.shown) {
          picture.shown.clearAllPoly();
          picture.shown = null;
        }
        if (shown && picture.selected) {
          const correct = picture.selected.getAttribute('correct');
          for (const area of map.getElementsByTagName('area')) {
            if (area.getAttribute('ref') === correct && area.draw) {
              area.draw();
              picture.shown = area;
            }
          }
        }
      },
    };
  }

  // Outlines for image-map areas: the original outline_area_same binding drew
  // them with jsGraphics on hover, and Show Me drew the correct one.
  function enableOutlines(doc) {
    const areas = Array.from(doc.getElementsByTagName('area'));
    if (!areas.length) return;
    const svgns = 'http://www.w3.org/2000/svg';
    function overlay() {
      const image = doc.querySelector('img[usemap]');
      if (!image) return null;
      let svg = doc.getElementById('cald-outlines');
      if (!svg) {
        svg = doc.createElementNS(svgns, 'svg');
        svg.id = 'cald-outlines';
        svg.setAttribute('aria-hidden', 'true');
        svg.style.cssText = 'position:absolute;pointer-events:none;overflow:visible';
        doc.body.appendChild(svg);
      }
      const box = image.getBoundingClientRect();
      svg.style.left = (box.left + doc.defaultView.scrollX) + 'px';
      svg.style.top = (box.top + doc.defaultView.scrollY) + 'px';
      svg.setAttribute('width', box.width);
      svg.setAttribute('height', box.height);
      return svg;
    }
    function clear() {
      const svg = doc.getElementById('cald-outlines');
      if (svg) svg.replaceChildren();
    }
    function outline(area) {
      const svg = overlay();
      if (!svg) return;
      const values = (area.getAttribute('coords') || '').split(',').map((v) => parseInt(v, 10));
      const shape = (area.getAttribute('shape') || '').toLowerCase();
      let mark;
      if (values.length === 3 || shape === 'circle') {
        mark = doc.createElementNS(svgns, 'circle');
        mark.setAttribute('cx', values[0]); mark.setAttribute('cy', values[1]); mark.setAttribute('r', values[2]);
      } else if (values.length === 4 || shape === 'rect') {
        mark = doc.createElementNS(svgns, 'rect');
        mark.setAttribute('x', Math.min(values[0], values[2])); mark.setAttribute('y', Math.min(values[1], values[3]));
        mark.setAttribute('width', Math.abs(values[2] - values[0])); mark.setAttribute('height', Math.abs(values[3] - values[1]));
      } else {
        mark = doc.createElementNS(svgns, 'polygon');
        const points = [];
        for (let i = 0; i + 1 < values.length; i += 2) points.push(values[i] + ',' + values[i + 1]);
        mark.setAttribute('points', points.join(' '));
      }
      mark.setAttribute('fill', 'none');
      mark.setAttribute('stroke', '#ee0017');
      mark.setAttribute('stroke-width', '2');
      svg.appendChild(mark);
    }
    for (const area of areas) {
      area.draw = () => outline(area);
      area.clearAllPoly = clear;
      area.addEventListener('mouseover', () => {
        clear();
        for (const other of areas) if (other.getAttribute('title') === area.getAttribute('title')) outline(other);
      });
      area.addEventListener('mouseout', clear);
    }
  }

  // The four inline handlers used by the supplied pages.
  function attachHandlers() {
    for (const element of document.querySelectorAll('[onclick]')) {
      const code = element.getAttribute('onclick');
      let match;
      if ((match = /^\s*top\.Exercises\.PEGuess\('(\d+)'\);?\s*$/.exec(code))) {
        const id = match[1];
        element.addEventListener('click', (event) => { event.preventDefault(); window.top.Exercises.PEGuess(id); });
      } else if (/^\s*top\.Exercises\.listClick\(this\);?\s*$/.test(code)) {
        element.addEventListener('click', (event) => { event.preventDefault(); window.top.Exercises.listClick(element); });
      } else {
        console.warn('exercise: unsupported inline handler: ' + code);
      }
    }
    enableOutlines(document);
  }

  function runOnload() {
    const code = document.body && document.body.getAttribute('onload');
    if (!code) return;
    let match;
    if (/^\s*top\.LoadManager\.onLoad\(document,\s*this\)\s*$/.test(code)) {
      window.top.LoadManager.onLoad(document, window);
    } else if ((match = /^\s*top\.Exercises\.setPictureCount\((\d+)\);/.exec(code))) {
      window.top.Exercises.setPictureCount(parseInt(match[1], 10));
    } else {
      console.warn('exercise: unsupported onload handler: ' + code);
    }
  }

  document.addEventListener('DOMContentLoaded', attachHandlers);
  window.addEventListener('load', () => {
    try {
      runOnload();
    } finally {
      document.documentElement.dataset.caldExercise = 'ready';
    }
  });
})();
