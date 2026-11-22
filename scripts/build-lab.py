#!/usr/bin/env python3
"""Build a self-contained offline notebook reader using only Python's standard library."""
from pathlib import Path
import json,io,tokenize,keyword,builtins,html,re,difflib
ROOT=Path(__file__).resolve().parents[1]
LAB=ROOT/'shared/lab'
def syntax(source,added=()):
 lines=source.splitlines(keepends=True); offsets=[0]
 for line in lines:offsets.append(offsets[-1]+len(line))
 spans=[];tokens=list(tokenize.generate_tokens(io.StringIO(source).readline))
 previous=''
 for i,t in enumerate(tokens):
  cls=None
  if t.type==tokenize.COMMENT:cls='comment'
  elif t.type==tokenize.STRING:cls='string'
  elif t.type==tokenize.NUMBER:cls='number'
  elif t.type==tokenize.NAME:
   if keyword.iskeyword(t.string):cls='keyword'
   elif previous in ('def','class'):cls='function' if previous=='def' else 'class'
   elif t.string in dir(builtins):cls='builtin'
   elif i+1<len(tokens) and tokens[i+1].string=='(':cls='function'
  if cls:spans.append((offsets[t.start[0]-1]+t.start[1],offsets[t.end[0]-1]+t.end[1],cls))
  if t.type not in (tokenize.NL,tokenize.NEWLINE,tokenize.INDENT,tokenize.DEDENT,tokenize.COMMENT):previous=t.string
 output=[]
 for n,line in enumerate(lines,1):
  begin=offsets[n-1];end=begin+len(line.rstrip('\r\n'));at=begin;parts=[]
  for left,right,cls in spans:
   l=max(left,begin);r=min(right,end)
   if l<r:
    parts.append(html.escape(source[at:l]));parts.append(f'<span class="tok-{cls}">{html.escape(source[l:r])}</span>');at=r
  parts.append(html.escape(source[at:end]))
  output.append(f'<span class="code-line{" added" if n in added else ""}"><span class="line-number" aria-hidden="true">{n}</span><span class="line-text">{"".join(parts)}</span></span>')
 return ''.join(output)
MATH={r'\epsilon':'ε',r'\alpha':'α',r'\gamma':'γ',r'\leftarrow':'←',r'\left[':'[',r'\right]':']',r'\max':'max',r'\times':'×',r'\text{row}':'row',r'\text{col}':'col'}
def inline(text):
 for a,b in MATH.items():text=text.replace(a,b)
 text=text.replace("_{a'}",' over a′').replace("a'",'a′').replace("s'",'s′')
 text=html.escape(text.replace('$',''))
 text=re.sub(r'`([^`]+)`',r'<code>\1</code>',text)
 return re.sub(r'\*\*([^*]+)\*\*',r'<strong>\1</strong>',text)
def markdown(source):
 out=[];list_type=None;fence=False;table=False
 for line in source.splitlines():
  text=line.strip()
  if text.startswith('```'):
   if list_type:out.append(f'</{list_type}>');list_type=None
   out.append('</code></pre>' if fence else '<pre><code>');fence=not fence;continue
  if fence:out.append(html.escape(line)+'\n');continue
  if text.startswith('|'):
   if not table:out.append('<div class="table-scroll"><table>');table=True
   if not re.fullmatch(r'[| :\-]+',text):out.append('<tr>'+''.join('<td>'+inline(c.strip())+'</td>' for c in text.strip('|').split('|'))+'</tr>')
   continue
  if table:out.append('</table></div>');table=False
  new='ul' if text.startswith('- ') else ('ol' if re.match(r'^\d+\. ',text) else None)
  if list_type and new!=list_type:out.append(f'</{list_type}>');list_type=None
  if new:
   if not list_type:out.append(f'<{new}>');list_type=new
   out.append('<li>'+inline(re.sub(r'^(- |\d+\. )','',text))+'</li>')
  elif re.match(r'^#{1,6} ',text):
   level=len(text.split(' ',1)[0]);out.append(f'<h{level}>'+inline(text[level+1:])+f'</h{level}>')
  elif text.startswith('$$'):out.append('<div class="equation">'+inline(text)+'</div>')
  elif text:out.append('<p>'+inline(text)+'</p>')
 if list_type:out.append(f'</{list_type}>')
 if table:out.append('</table></div>')
 if fence:out.append('</code></pre>')
 return ''.join(out)
def build():
 problems=[]
 for entry in json.loads((LAB/'problems.json').read_text()):
  original=json.loads((LAB/'notebooks'/f"{entry['id']}.original.ipynb").read_text())
  solved=json.loads((LAB/'notebooks'/f"{entry['id']}.solved.ipynb").read_text())
  assert len(solved['cells'])>=len(original['cells'])
  cells=[]
  for i,s in enumerate(solved['cells']):
   o=original['cells'][i] if i<len(original['cells']) else dict(source=[],cell_type=s['cell_type'])
   assert o['cell_type']==s['cell_type']
   a=''.join(o['source']);b=''.join(s['source']);cell=dict(type=s['cell_type'],original=a,solved=b)
   added=[];pieces=[]
   for op,left,right,start,end in difflib.SequenceMatcher(None,a.splitlines(keepends=True),b.splitlines(keepends=True),autojunk=False).get_opcodes():
    if op in ('insert','replace'):
     added.extend(range(start+1,end+1));pieces.extend(b.splitlines(keepends=True)[start:end])
   if a!=b:cell['solution']=''.join(pieces)
   if s['cell_type']=='code':
    cell['solvedHtml']=syntax(b,added)
   else:cell['html']=markdown(b)
   cells.append(cell)
  problems.append(dict(entry,cells=cells))
 data=json.dumps(problems,ensure_ascii=False,separators=(',',':')).replace('<','\\u003c').replace('>','\\u003e').replace('&','\\u0026')
 page='''<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data:; connect-src 'none'; object-src 'none'; base-uri 'none'; form-action 'none'"><title>Lab page</title><style>'''+(LAB/'lab.css').read_text()+'''</style></head><body><main class="shell"><section id="library"><header class="intro"><div class="brand"><span class="brand-mark" aria-hidden="true"><svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"><path d="m8 7-5 5 5 5m8-10 5 5-5 5m-3-13-2 16"/></svg></span><h1>Lab page</h1></div><span class="offline">Offline</span></header><section class="search-panel" aria-label="Find a problem"><label class="sr-only" for="problem-search">Find a problem</label><div class="search-editor"><svg class="search-icon" aria-hidden="true" width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6"><circle cx="10.5" cy="10.5" r="6.5"/><path d="m16 16 5 5"/></svg><textarea id="problem-search" rows="2" spellcheck="false" placeholder="Find a problem…&#10;or paste any code cell" aria-describedby="search-help" maxlength="100000"></textarea><button class="paste-button" id="paste-search" type="button" aria-label="Paste from clipboard" title="Paste from clipboard"><svg aria-hidden="true" width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"><rect x="8" y="3" width="8" height="4" rx="1"/><path d="M8 5H6a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V7a2 2 0 0 0-2-2h-2M9 12h6m-6 4h4"/></svg></button></div><div class="search-options"><fieldset><legend class="sr-only">Search mode</legend><label><input type="radio" name="search-mode" value="keyword" checked><span>Keyword</span></label><label><input type="radio" name="search-mode" value="semantic"><span>Semantic</span></label></fieldset><button class="plain-button" id="clear-search" type="button" aria-label="Clear search" title="Clear search">Clear <span aria-hidden="true">×</span></button></div></section><p class="subtle" id="search-help">Exact phrase matching; ignores case and spacing.</p><p class="subtle" id="search-status" role="status" aria-live="polite">All 20 problems</p><p class="empty-search" id="empty-search" hidden>No matching problems. Try a shorter phrase or switch to Semantic.</p><div class="library-grid" id="problem-grid"></div></section><section class="notebook" id="notebook" hidden><div class="notebook-toolbar"><button class="plain-button" id="all-problems">← All problems</button><div class="cell-filter"><span>All cells</span><button class="cell-switch" id="relevant" role="switch" aria-checked="false" aria-label="Show relevant cells only"><span></span></button><span>Relevant cells</span></div></div><div class="eyebrow" id="problem-number"></div><h1 id="problem-title"></h1><p class="subtle" id="problem-id"></p><p class="legend" id="legend"><span class="legend-swatch"></span>Highlighted code lines are our additions.</p><p class="source-note" id="problem-note" hidden></p><div id="cells"></div><p class="viewer-note">Original scaffold preserved. This library displays code; it does not execute Python.</p></section><p class="status" role="status" aria-live="polite" id="copy-status"></p></main><script id="lab-data" type="application/json">'''+data+'''</script><script>'''+(LAB/'search.js').read_text()+'\n'+(LAB/'lab.js').read_text()+'''</script></body></html>'''
 (LAB/'index.html').write_text(page)
 # Embed into Linux so install/release/update do not need any new runtime files.
 (ROOT/'shared/lab_page.inc').write_text('/* Generated by scripts/build-lab.py. */\n'+''.join(json.dumps(line,ensure_ascii=False)+'\n' for line in page.splitlines(keepends=True)))
 print('Built offline library:',len(page.encode()),'bytes;',len(problems),'solved notebooks')
if __name__=='__main__':build()
