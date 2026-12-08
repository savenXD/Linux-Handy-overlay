'use strict';
(() => {
  const page = document.getElementById('coi');
  const query = document.getElementById('coi-query');
  const results = document.getElementById('coi-results');
  const cards = document.getElementById('coi-cards');
  const status = document.getElementById('coi-status');
  const host = window.chrome?.webview;
  const stopWords = new Set('a an and are at be by for from in is it of on or that the to was were which with'.split(' '));
  const qualifiers = new Set(['no', 'not', 'never', 'except', 'only', 'without', 'neither', 'cannot']);
  let index;
  let open = false;
  let typing = false;

  function words(text) {
    const normalized = text.normalize('NFKD').toLowerCase()
      .replace(/\p{M}/gu, '').replace(/['’]s\b/g, '').replace(/['’]/g, '')
      .replace(/\b(\d+)\s*[-–]\s*([a-z])\b/g, '$1$2')
      .replace(/\b(article\s+\d+)\s+([a-z])\b/g, '$1$2');
    return normalized.match(/[\p{L}\p{N}]+/gu) || [];
  }

  function buildIndex(bank) {
    const postings = new Map();
    bank.forEach((row, id) => {
      const add = (text, weight) => {
        for (const term of new Set(words(text))) {
          if (stopWords.has(term)) continue;
          if (!postings.has(term)) postings.set(term, new Map());
          const entries = postings.get(term);
          entries.set(id, Math.max(entries.get(id) || 0, weight));
        }
      };
      add(row.question, 1.6);
      for (const option of row.options) add(option, 1);
      if (row.answerOverride) add(row.answerOverride, 1);
    });
    return postings;
  }

  function requiresExactMatch(term) {
    return /^\p{N}/u.test(term) || qualifiers.has(term);
  }

  function matchesFor(term, exact, required) {
    if (required) return exact || new Map();

    // A word can be both a full word and a prefix, such as "court" in "courts".
    const matches = new Map(exact);
    if (term.length >= (exact ? 4 : 3) && /^\p{L}+$/u.test(term)) {
      for (const [word, entries] of index) {
        if (word === term || !word.startsWith(term)) continue;
        for (const [id, weight] of entries) {
          matches.set(id, Math.max(matches.get(id) || 0, weight * 0.6));
        }
      }
    }
    return matches;
  }

  function search(terms) {
    index ??= buildIndex(coiBank);
    const scores = new Map();
    let requiredTerms = 0;
    for (const term of terms) {
      const required = requiresExactMatch(term);
      if (required) requiredTerms++;
      const exact = index.get(term);
      const matches = matchesFor(term, exact, required);
      const rarity = 1 + Math.log((coiBank.length + 1) / (matches.size + 1));
      for (const [id, weight] of matches) {
        if (!scores.has(id)) scores.set(id, {id, terms: 0, exact: 0, required: 0, score: 0});
        const match = scores.get(id);
        match.terms++;
        if (exact?.has(id)) match.exact++;
        if (required) match.required++;
        match.score += weight * rarity;
      }
    }
    const minimum = Math.min(terms.length, Math.max(2, terms.length - 1));
    const candidates = [...scores.values()].filter(match => match.required === requiredTerms && match.terms >= minimum);
    candidates.sort((a, b) => b.terms - a.terms || b.exact - a.exact || b.score - a.score || a.id - b.id);
    const coverage = candidates[0]?.terms || 0;
    return {
      coverage,
      rows: candidates.filter(match => match.terms === coverage).map(match => coiBank[match.id]),
    };
  }

  function answerText(row) {
    if (row.answerOverride) return row.answerOverride;
    const answer = row.options[row.keyedOption];
    if (!/^all of the above\.?$/i.test(answer)) return answer;
    return `${answer} (${row.options.slice(0, row.keyedOption).join(', ')})`;
  }

  function render() {
    const terms = [...new Set(words(query.value).filter(word => !stopWords.has(word)))].sort();
    const {coverage, rows} = terms.length ? search(terms) : {coverage: 0, rows: []};
    const fragment = document.createDocumentFragment();
    const shown = new Set();
    for (const row of rows) {
      const answer = answerText(row);
      const label = JSON.stringify([words(row.question), words(answer)]);
      if (shown.has(label)) continue;
      shown.add(label);

      const card = document.createElement('div');
      const question = document.createElement('h2');
      const solution = document.createElement('p');
      const answerLabel = document.createElement('strong');
      card.className = 'coi-card';
      question.textContent = row.question;
      answerLabel.textContent = 'Answer: ';
      solution.append(answerLabel, answer);
      card.append(question, solution);
      fragment.append(card);
    }
    cards.replaceChildren(fragment);
    status.classList.toggle('coi-visually-hidden', shown.size > 0 && coverage === terms.length);
    if (!terms.length) status.textContent = 'Type a few words to search.';
    else if (!shown.size) status.textContent = 'No matching questions.';
    else if (coverage < terms.length) status.textContent = `Closest matches (${coverage} of ${terms.length} words).`;
    else status.textContent = shown.size === 1 ? '1 matching question.' : `${shown.size} matching questions.`;
    results.scrollTop = 0;
  }

  function reportFocus(active) {
    host?.postMessage({type: 'coi-focus', active});
  }

  function showSearch(active) {
    if (active === open) return;
    open = active;
    if (open) query.focus({preventScroll: true});
    else query.blur();
  }

  query.addEventListener('input', render);
  query.addEventListener('keydown', event => {
    if (event.key === 'Escape' && query.value) {
      event.preventDefault();
      query.value = '';
      render();
    } else if (event.key === 'PageDown' || event.key === 'PageUp') {
      event.preventDefault();
      results.scrollTop += results.clientHeight * (event.key === 'PageDown' ? 1 : -1);
    }
  });
  query.addEventListener('focus', () => reportFocus(true));
  query.addEventListener('blur', () => reportFocus(false));
  query.addEventListener('pointerdown', () => {
    if (!typing && document.activeElement === query) reportFocus(true);
  });
  window.addEventListener('cronq-app-state', ({detail}) => {
    typing = detail.mode === 'overlay';
    showSearch(detail.app === 'coi' && !detail.popup);
  });
  render();
  showSearch(!page.hidden && document.getElementById('popup').hidden);
})();
