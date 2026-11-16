window.caldProbe = {
  click(node) {
    for (const type of ['mousedown', 'mouseup', 'click'])
      node.dispatchEvent(new MouseEvent(type, {bubbles: true, cancelable: true}));
  },
  answer(family) {
    const click = node => this.click(node);
    if (family === 'select') {
      const fields = [...document.querySelectorAll('select')];
      for (let i = 0; i < 2; ++i) {
        fields[i].selectedIndex = [...fields[i].options].findIndex(o =>
          i === 0 ? o.hasAttribute('correct') : !o.hasAttribute('correct') && o.index > 0);
        fields[i].dispatchEvent(new Event('change', {bubbles: true}));
      }
    } else if (family === 'radio') {
      const questions = [...document.querySelectorAll('[logic=radioQuestion]')];
      click(questions[0].querySelector('[correct="1"]'));
      click(questions[1].querySelector('[correct="0"]'));
    } else if (family === 'multi') {
      const questions = [...document.querySelectorAll('[logic=multiQuestion]')];
      questions[0].querySelectorAll('[correct="1"]').forEach(click);
      questions[1].querySelectorAll('[correct="1"]').forEach(click);
      click(questions[1].querySelector('[correct="0"]'));
    } else {
      const field = document.querySelector('input[correct2]');
      const other = [...document.querySelectorAll('input[logic=inputReceiver]')].find(n => n !== field);
      field.value = ' ' + field.getAttribute('correct2').toUpperCase() + '! ';
      other.value = 'zzzwrong';
      for (const input of [field, other])
        input.dispatchEvent(new KeyboardEvent('keypress', {bubbles: true, key: 'a', charCode: 97}));
    }
    return true;
  },
  pictureReady() {
    return ['pehead', 'pelist', 'htmlmap'].every(id => {
      const doc = document.getElementById(id).contentDocument;
      return doc && doc.readyState === 'complete';
    }) && document.getElementById('htmlmap').contentDocument.querySelectorAll('area').length > 0
      && document.getElementById('htmlmap').contentDocument.querySelector('img').naturalWidth > 0
      && document.getElementById('pelist').contentDocument.querySelectorAll('a.listlink').length > 0;
  },
  choosePicture() {
    document.getElementById('pelist').contentDocument.querySelector('a[correct="96542"]').click();
    return true;
  },
  guessPicture(id) {
    document.getElementById('htmlmap').contentDocument.querySelector('area[ref="' + id + '"]').click();
    return true;
  },
  outlines() {
    return document.getElementById('htmlmap').contentDocument.querySelectorAll('#cald-outlines *').length;
  },
  lookup() {
    const span = document.createElement('span');
    span.textContent = 'dictionary';
    document.body.appendChild(span);
    const range = document.createRange();
    range.selectNodeContents(span);
    const selection = getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
    document.dispatchEvent(new MouseEvent('dblclick', {bubbles: true}));
    return true;
  }
};
true;
