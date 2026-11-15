document.addEventListener('dblclick', () => {
  const selection = window.getSelection();
  const text = selection ? selection.toString().trim() : '';
  if (text && text.length <= 256) {
    // The scroll offset lets the native history return to this reading position.
    window.location.href = 'cald://action/lookup?text=' + encodeURIComponent(text) +
      '&scroll=' + Math.max(0, Math.round(window.scrollY));
  }
});

// Like the original SelectInEntry binding: clicking a block (not a link or
// control) selects it, which focuses it and plays its pronunciation.
const BLOCKS = '.source-gwblock[id],.source-idiom[id],.source-runon[id],.source-posblock[id],.source-phrasal_verb[id],.source-phraserec[id]';
document.addEventListener('click', (event) => {
  if (event.detail > 1 || event.target.closest('a,summary,button,input,area')) return;
  const block = event.target.closest(BLOCKS);
  if (!block || block.classList.contains('cald-focus')) return;
  document.querySelectorAll('.cald-focus,.cald-context').forEach(e => e.classList.remove('cald-focus', 'cald-context'));
  block.classList.add('cald-focus');
  window.location.href = 'cald://action/select?id=' + encodeURIComponent(block.id);
});
