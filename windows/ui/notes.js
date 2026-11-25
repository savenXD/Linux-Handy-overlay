'use strict';
(() => {
  const UNITS = [
    {
      id: 'unit3',
      title: 'Unit 3 — Trees',
      questions: [
        {
          name: 'BST Deletion',
          code: "def delete(root, x):\n    if root is None:\n        return None\n\n    if x < root.data:\n        root.left = delete(root.left, x)\n    elif x > root.data:\n        root.right = delete(root.right, x)\n    else:\n        if root.left is None:\n            return root.right\n        if root.right is None:\n            return root.left\n\n        temp = root.right\n        while temp.left:\n            temp = temp.left\n\n        root.data = temp.data\n        root.right = delete(root.right, temp.data)\n\n    return root"
        },
        {
          name: 'Huffman Encoding',
          code: "from heapq import heappush, heappop\n\ndef huffman(chars, freqs):\n    q = []\n    for i in range(len(chars)):\n        heappush(q, (freqs[i], i, chars[i]))\n\n    i = len(chars)\n    while len(q) > 1:\n        a = heappop(q)\n        b = heappop(q)\n        heappush(q, (a[0] + b[0], i, (a[2], b[2])))\n        i += 1\n\n    ans = []\n    def dfs(node, code):\n        if isinstance(node, str):\n            ans.append(code or '0')\n            return\n        dfs(node[0], code + '0')\n        dfs(node[1], code + '1')\n\n    if q:\n        dfs(q[0][2], '')\n    return ans"
        },
        {
          name: 'Level Order BFS',
          code: "def levelOrder(root):\n    if not root:\n        return []\n\n    q = [root]\n    ans = []\n\n    for node in q:\n        ans.append(node.data)\n        if node.left:\n            q.append(node.left)\n        if node.right:\n            q.append(node.right)\n\n    return ans"
        },
        {
          name: 'Left View',
          code: "def leftView(root):\n    ans = []\n\n    def dfs(node, level):\n        if not node:\n            return\n\n        if level == len(ans):\n            ans.append(node.data)\n\n        dfs(node.left, level + 1)\n        dfs(node.right, level + 1)\n\n    dfs(root, 0)\n    return ans"
        },
        {
          name: 'Balanced Tree',
          code: "def height(root):\n    if not root:\n        return 0\n    return 1 + max(height(root.left), height(root.right))\n\ndef isBalanced(root):\n    if not root:\n        return True\n\n    l = height(root.left)\n    r = height(root.right)\n\n    return abs(l-r) <= 1 and isBalanced(root.left) and isBalanced(root.right)"
        },
        {
          name: 'Tree Diameter',
          code: "def diameter(root):\n    best = 0\n\n    def height(node):\n        nonlocal best\n        if not node:\n            return 0\n\n        l = height(node.left)\n        r = height(node.right)\n\n        best = max(best, l + r)\n        return 1 + max(l, r)\n\n    height(root)\n    return best"
        },
        {
          name: 'Build Tree Inorder Preorder',
          code: "def buildTree(ino, pre):\n    if not pre:\n        return None\n\n    root = Node(pre[0])\n    i = ino.index(pre[0])\n\n    root.left = buildTree(ino[:i], pre[1:i+1])\n    root.right = buildTree(ino[i+1:], pre[i+1:])\n\n    return root"
        },
        {
          name: 'AVL Right Rotation',
          code: "def rotateRight(self, y):\n    x = y.left\n\n    x.right, y.left = y, x.right\n\n    y.ht = 1 + max(self.height(y.left), self.height(y.right))\n    x.ht = 1 + max(self.height(x.left), self.height(x.right))\n\n    return x"
        }
      ]
    },
    {
      id: 'unit4',
      title: 'Unit 4 — Graphs',
      questions: [
        {
          name: 'DFS - Adjacency List and Matrix',
          code: "# Adjacency List\nvisited = set()\n\ndef dfs(u):\n    visited.add(u)\n    print(u, end=' ')\n\n    for v in g[u]:\n        if v not in visited:\n            dfs(v)\n\n\n# Adjacency Matrix\nvisited = set()\n\ndef dfs_matrix(u):\n    visited.add(u)\n    print(u, end=' ')\n\n    for v in range(len(g)):\n        if g[u][v] == 1 and v not in visited:\n            dfs_matrix(v)"
        },
        {
          name: 'BFS',
          code: "def bfs(start):\n    q = [start]\n    visited = {start}\n\n    while q:\n        u = q.pop(0)\n        print(u, end=' ')\n\n        for v in g[u]:\n            if v not in visited:\n                visited.add(v)\n                q.append(v)"
        },
        {
          name: 'BFS Level by Level - Matrix',
          code: "def bfs_traversal(adj_matrix, start, n):\n    q = [start]\n    visited = {start}\n\n    while q:\n        level = []\n\n        for _ in range(len(q)):\n            u = q.pop(0)\n            level.append(u)\n\n            for v in range(n):\n                if adj_matrix[u][v] == 1 and v not in visited:\n                    visited.add(v)\n                    q.append(v)\n\n        print(*level, end=' \\n')"
        },
        {
          name: 'Minimum Operations to Connect Network',
          code: "def makeConnected(n, edges):\n    if len(edges) < n-1:\n        return -1\n\n    g = [[] for _ in range(n)]\n\n    for u, v in edges:\n        g[u].append(v)\n        g[v].append(u)\n\n    visited = set()\n    count = 0\n\n    def dfs(u):\n        visited.add(u)\n\n        for v in g[u]:\n            if v not in visited:\n                dfs(v)\n\n    # Count connected components\n    for i in range(n):\n        if i not in visited:\n            dfs(i)\n            count += 1\n\n    return count-1"
        },
        {
          name: 'NASA Space Agency',
          code: "def countPairs(n, edges):\n    g = [[] for _ in range(n)]\n\n    for u, v in edges:\n        g[u].append(v)\n        g[v].append(u)\n\n    visited = set()\n    ans = []\n\n    def dfs(u):\n        visited.add(u)\n        group.append(u)\n\n        for v in g[u]:\n            if v not in visited:\n                dfs(v)\n\n    # Find connected components\n    for i in range(n):\n        if i not in visited:\n            group = []\n            dfs(i)\n            ans.append(group)\n\n    # All possible pairs\n    total = n*(n-1)//2\n\n    # Remove same-country pairs\n    for group in ans:\n        k = len(group)\n        total -= k*(k-1)//2\n\n    return total"
        },
        {
          name: "Topological Sort - Kahn's Algorithm",
          code: "import heapq\n\ndef kahn(g, n, di):\n    ans = []\n    q = []\n\n    for i in range(n):\n        if di[i] == 0:\n            heapq.heappush(q, i)\n\n    while q:\n        u = heapq.heappop(q)\n        ans.append(u)\n\n        for v in g[u]:\n            di[v] -= 1\n\n            if di[v] == 0:\n                heapq.heappush(q, v)\n\n    if len(ans) == n:\n        return ans\n\n    return -1"
        },
        {
          name: 'Island Quest - Count Islands',
          code: "def countIslands(grid):\n    n = len(grid)\n    m = len(grid[0])\n\n    def dfs(r, c):\n        if not (0 <= r < n and 0 <= c < m):\n            return\n\n        if grid[r][c] == 0:\n            return\n\n        # Mark land as visited\n        grid[r][c] = 0\n\n        dfs(r+1, c)\n        dfs(r-1, c)\n        dfs(r, c+1)\n        dfs(r, c-1)\n\n    count = 0\n\n    for r in range(n):\n        for c in range(m):\n            if grid[r][c] == 1:\n                count += 1\n                dfs(r, c)\n\n    return count"
        },
        {
          name: 'Franky the Painter - Flood Fill',
          code: "def floodFill(grid, r, c, color):\n    n = len(grid)\n    m = len(grid[0])\n    old = grid[r][c]\n\n    def dfs(r, c):\n        if not (0 <= r < n and 0 <= c < m):\n            return\n\n        if grid[r][c] != old:\n            return\n\n        # Change current cell color\n        grid[r][c] = color\n\n        dfs(r+1, c)\n        dfs(r-1, c)\n        dfs(r, c+1)\n        dfs(r, c-1)\n\n    if old != color:\n        dfs(r, c)\n\n    return grid"
        },
        {
          name: 'Cycle Detection - Undirected Graph',
          code: "def hasCycle(g):\n    visited = set()\n\n    def dfs(u, parent):\n        visited.add(u)\n\n        for v in g[u]:\n            # Ignore the vertex we came from\n            if v == parent:\n                continue\n\n            if v in visited:\n                return True\n\n            if dfs(v, u):\n                return True\n\n        return False\n\n    # Check every component\n    for i in range(len(g)):\n        if i not in visited:\n            if dfs(i, -1):\n                return True\n\n    return False"
        },
        {
          name: 'Bipartite Graph',
          code: "def isBipartite(g):\n    n = len(g)\n    color = [-1]*n\n\n    def dfs(u):\n        for v in g[u]:\n            if color[v] == -1:\n                # Assign opposite color\n                color[v] = 1-color[u]\n\n                if not dfs(v):\n                    return False\n\n            elif color[v] == color[u]:\n                return False\n\n        return True\n\n    for i in range(n):\n        if color[i] == -1:\n            color[i] = 0\n\n            if not dfs(i):\n                return False\n\n    return True"
        },
        {
          name: 'Mother Vertex - Minimum Index',
          code: "def find_mother_vertex(N, edges):\n    if N == 0:\n        return -1\n\n    g = [[] for _ in range(N)]\n    rev = [[] for _ in range(N)]\n\n    for u, v in edges:\n        g[u].append(v)\n        rev[v].append(u)\n\n    def dfs(u, graph, visited):\n        stack = [u]\n\n        while stack:\n            x = stack.pop()\n\n            if x not in visited:\n                visited.add(x)\n                stack.extend(graph[x])\n\n    visited = set()\n\n    # Find possible mother vertex\n    for i in range(N):\n        if i not in visited:\n            dfs(i, g, visited)\n            candidate = i\n\n    # Verify mother vertex\n    visited = set()\n    dfs(candidate, g, visited)\n\n    if len(visited) != N:\n        return -1\n\n    # Find all other mother vertices\n    visited = set()\n    dfs(candidate, rev, visited)\n\n    return min(visited)"
        }
      ]
    }
  ];

  const KEYWORDS = new Set([
    'False', 'None', 'True', 'and', 'as', 'assert', 'async', 'await', 'break',
    'class', 'continue', 'def', 'del', 'elif', 'else', 'except', 'finally',
    'for', 'from', 'global', 'if', 'import', 'in', 'is', 'lambda', 'nonlocal',
    'not', 'or', 'pass', 'raise', 'return', 'try', 'while', 'with', 'yield'
  ]);
  const BUILTINS = new Set([
    'self', 'len', 'range', 'max', 'min', 'abs', 'isinstance', 'str', 'int',
    'float', 'list', 'dict', 'set', 'tuple', 'bool', 'enumerate', 'sorted',
    'sum', 'any', 'all', 'print', 'zip', 'map', 'filter', 'heappush', 'heappop'
  ]);

  function highlightPython(code, pre) {
    pre.textContent = '';
    const tokenRe = /(#[^\n]*)|('(?:\\.|[^'\\])*'|"(?:\\.|[^"\\])*")|\b(\d+(?:\.\d+)?)\b|\b([A-Za-z_]\w*)\b|([+\-*/%=<>!&|^~]+)|([^#"'0-9A-Za-z_+\-*/%=<>!&|^~]+)/g;
    let expectFn = false;
    let m;
    while ((m = tokenRe.exec(code)) !== null) {
      const [full, cmt, str, num, ident, op, other] = m;
      if (other) {
        if (!/^\s+$/.test(other)) expectFn = false;
        pre.appendChild(document.createTextNode(other));
        continue;
      }
      const span = document.createElement('span');
      if (cmt) span.className = 'py-cmt';
      else if (str) span.className = 'py-str';
      else if (num) span.className = 'py-num';
      else if (op) span.className = 'py-op';
      else if (ident) {
        if (expectFn) {
          span.className = 'py-fn';
          expectFn = false;
        } else if (KEYWORDS.has(ident)) {
          span.className = 'py-kw';
          expectFn = ident === 'def' || ident === 'class';
        } else if (BUILTINS.has(ident)) {
          span.className = 'py-bi';
        } else {
          pre.appendChild(document.createTextNode(full));
          continue;
        }
      }
      span.textContent = full;
      pre.appendChild(span);
    }
  }

  const host = window.chrome && window.chrome.webview;
  const copyCode = text => {
    if (host) host.postMessage({type: 'copy', text});
    else if (navigator.clipboard) navigator.clipboard.writeText(text).catch(() => {});
  };

  let activeUnitId = null;

  function render() {
    const root = document.getElementById('notes');
    if (!root) return;
    root.textContent = '';

    const bar = document.createElement('div');
    bar.className = 'notes-bar';
    const title = document.createElement('span');
    title.className = 'notes-title';

    const unit = UNITS.find(u => u.id === activeUnitId);
    if (!unit) {
      title.textContent = 'Units';
      bar.appendChild(title);
      root.appendChild(bar);

      const list = document.createElement('div');
      list.className = 'notes-list';
      for (const u of UNITS) {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'unit-card';
        const left = document.createElement('span');
        left.className = 'unit-card-name';
        left.textContent = u.title;
        const right = document.createElement('span');
        right.className = 'unit-card-meta';
        right.textContent = u.questions.length ? `${u.questions.length} topics` : 'Empty';
        btn.append(left, right);
        btn.addEventListener('click', () => { activeUnitId = u.id; render(); });
        list.appendChild(btn);
      }
      root.appendChild(list);
      return;
    }

    title.textContent = unit.title;
    const back = document.createElement('button');
    back.type = 'button';
    back.className = 'notes-back';
    back.textContent = '← Units';
    back.addEventListener('click', () => { activeUnitId = null; render(); });
    bar.append(title, back);
    root.appendChild(bar);

    const list = document.createElement('div');
    list.className = 'notes-list';
    if (!unit.questions.length) {
      const empty = document.createElement('div');
      empty.className = 'unit-card-meta';
      empty.textContent = 'No questions added yet.';
      list.appendChild(empty);
    } else {
      unit.questions.forEach((q, idx) => {
        const item = document.createElement('div');
        item.className = 'q-item';

        const head = document.createElement('button');
        head.type = 'button';
        head.className = 'q-head';
        const label = document.createElement('span');
        label.textContent = `${idx + 1}. ${q.name}`;
        const chev = document.createElement('span');
        chev.className = 'q-chev';
        chev.textContent = '▸';
        head.append(label, chev);

        const body = document.createElement('div');
        body.className = 'q-body';
        body.hidden = true;

        const tools = document.createElement('div');
        tools.className = 'q-tools';
        const lang = document.createElement('span');
        lang.textContent = 'Python';
        const copyBtn = document.createElement('button');
        copyBtn.type = 'button';
        copyBtn.className = 'q-copy';
        copyBtn.textContent = 'Copy';
        copyBtn.addEventListener('click', e => {
          e.stopPropagation();
          copyCode(q.code);
          copyBtn.textContent = 'Copied';
          setTimeout(() => { copyBtn.textContent = 'Copy'; }, 1000);
        });
        tools.append(lang, copyBtn);

        const pre = document.createElement('pre');
        pre.className = 'q-code';
        highlightPython(q.code, pre);

        body.append(tools, pre);
        head.addEventListener('click', () => {
          body.hidden = !body.hidden;
          chev.textContent = body.hidden ? '▸' : '▾';
        });

        item.append(head, body);
        list.appendChild(item);
      });
    }
    root.appendChild(list);
  }

  window.addEventListener('DOMContentLoaded', render);
})();
