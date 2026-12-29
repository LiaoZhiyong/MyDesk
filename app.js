/* ============================================================
   Mydesk · 桌面抽屉 — 轻量 IM 列表式界面原型交互
   说明：全部数据为前端模拟，用于展示界面与交互状态，不读写系统应用。
   ============================================================ */

(() => {
  'use strict';

  /* ---------- 工具函数 ---------- */

  const $ = (selector, root = document) => root.querySelector(selector);
  const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

  const icon = (name, size = 16, cls = '') =>
    `<svg class="ic ${cls}" width="${size}" height="${size}" aria-hidden="true"><use href="#i-${name}"></use></svg>`;

  const escapeHTML = (value = '') =>
    String(value).replace(/[&<>"']/g, (ch) => ({
      '&': '&amp;',
      '<': '&lt;',
      '>': '&gt;',
      '"': '&quot;',
      "'": '&#39;',
    }[ch]));

  const fmtAgo = (minutes) => {
    if (minutes == null) return '';
    if (minutes <= 1) return '刚刚';
    if (minutes < 60) return `${Math.round(minutes)} 分钟前`;
    if (minutes < 1440) return `${Math.floor(minutes / 60)} 小时前`;
    if (minutes < 10080) return `${Math.floor(minutes / 1440)} 天前`;
    return `${Math.floor(minutes / 10080)} 周前`;
  };

  /* ---------- 模拟应用图标（纯内联 SVG / CSS 绘制） ---------- */

  const APP_ICONS = {
    wechat: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path fill="#fff" d="M19.8 8C12.2 8 6 13.2 6 19.7c0 3.6 2.1 6.9 5.4 9l-1.4 4.3 4.9-2.4c1.6.4 3.3.7 4.9.7.5 0 1 0 1.5-.1-.3-.8-.4-1.7-.4-2.6 0-5.9 5.5-10.7 12.4-10.7.5 0 .9 0 1.4.1C33 12.3 27.1 8 19.8 8Z"/>
      <circle cx="15.2" cy="18.2" r="1.8" fill="#17b95c"/>
      <circle cx="24.4" cy="18.2" r="1.8" fill="#17b95c"/>
      <path fill="#fff" d="M42 29.2c0-5.3-5-9.6-11.2-9.6s-11.2 4.3-11.2 9.6 5 9.6 11.2 9.6c1.4 0 2.7-.2 4-.6l4 2.1-1.1-3.5c2.6-1.9 4.3-4.5 4.3-7.6Z"/>
      <circle cx="27" cy="27.8" r="1.4" fill="#17b95c"/>
      <circle cx="34.6" cy="27.8" r="1.4" fill="#17b95c"/>
    </svg>`,
    chrome: `<span class="chrome-mark" aria-hidden="true"></span>`,
    vscode: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path fill="#fff" d="M35.4 8.8 22.9 20.6 13.6 13.5 9 16.4v15.2l4.6 2.9 9.3-7.1 12.5 11.8 4.6-2.4V11.2l-4.6-2.4Zm-.6 8.4v13.6L26.6 24l8.2-6.8Z"/>
    </svg>`,
    notion: `<span class="notion-mark" aria-hidden="true">N</span>`,
    figma: `<svg class="figma-mark" viewBox="0 0 38 57" aria-hidden="true">
      <path fill="#0acf83" d="M9.5 57c5.2 0 9.5-4.3 9.5-9.5V38H9.5C4.3 38 0 42.3 0 47.5S4.3 57 9.5 57Z"/>
      <path fill="#a259ff" d="M0 28.5C0 23.3 4.3 19 9.5 19H19v19H9.5C4.3 38 0 33.7 0 28.5Z"/>
      <path fill="#f24e1e" d="M0 9.5C0 4.3 4.3 0 9.5 0H19v19H9.5C4.3 19 0 14.7 0 9.5Z"/>
      <path fill="#ff7262" d="M19 0h9.5C33.7 0 38 4.3 38 9.5S33.7 19 28.5 19H19V0Z"/>
      <path fill="#1abcfe" d="M38 28.5c0 5.2-4.3 9.5-9.5 9.5S19 33.7 19 28.5s4.3-9.5 9.5-9.5 9.5 4.3 9.5 9.5Z"/>
    </svg>`,
    photoshop: `<b class="letter-mark" style="color:#31a8ff" aria-hidden="true">Ps</b>`,
    illustrator: `<b class="letter-mark" style="color:#ff9a00" aria-hidden="true">Ai</b>`,
    premiere: `<b class="letter-mark" style="color:#a19bff" aria-hidden="true">Pr</b>`,
    blender: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <circle cx="21.5" cy="27" r="11.4" fill="none" stroke="#f5792a" stroke-width="6.4"/>
      <circle cx="21.5" cy="27" r="4.2" fill="#265787"/>
      <path d="M28.5 13.5 39 8l-2.6 9.4-8.4 2.3-2.5-6.2Z" fill="#f5792a"/>
    </svg>`,
    capcut: `<svg viewBox="0 0 48 48" fill="none" stroke="#fff" stroke-width="5" stroke-linecap="round" aria-hidden="true">
      <path d="M9 14c6.6.3 11 4.2 15 10s8.4 9.7 15 10"/>
      <path d="M39 14c-6.6.3-11 4.2-15 10s-8.4 9.7-15 10"/>
    </svg>`,
    terminal: `<svg viewBox="0 0 48 48" fill="none" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <path d="M11 15l9.5 8.5L11 32" stroke="#c9f36c" stroke-width="4.2"/>
      <path d="M25 33.5h12" stroke="#fff" stroke-width="4.2"/>
    </svg>`,
    github: `<svg viewBox="0 0 48 48" fill="none" aria-hidden="true">
      <circle cx="15" cy="15" r="4" fill="#fff"/>
      <circle cx="15" cy="34" r="4" fill="#fff"/>
      <circle cx="33" cy="19" r="4" fill="#fff"/>
      <path d="M15 19v11M33 23c0 7-6 6-12 7" stroke="#fff" stroke-width="3.2" stroke-linecap="round"/>
    </svg>`,
    docker: `<svg viewBox="0 0 48 48" fill="#fff" aria-hidden="true">
      <rect x="10" y="21" width="5.2" height="5.2" rx="1"/>
      <rect x="16.4" y="21" width="5.2" height="5.2" rx="1"/>
      <rect x="22.8" y="21" width="5.2" height="5.2" rx="1"/>
      <rect x="16.4" y="14.8" width="5.2" height="5.2" rx="1"/>
      <rect x="22.8" y="14.8" width="5.2" height="5.2" rx="1"/>
      <rect x="29.2" y="21" width="5.2" height="5.2" rx="1"/>
      <path d="M7 29h33.5c-.6 7-5.2 11-13.2 11h-7.6C12 40 8.2 36 7 29Z"/>
      <path d="M38 25c2.2.3 4 .2 5.6-.8-.8 2.4-2.2 3.7-4.6 4.2l-1-3.4Z"/>
    </svg>`,
    postman: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path d="M38 10 9 22.5l11 4.2L24.4 38 38 10Z" fill="#fff"/>
      <path d="M20 26.7 38 10" stroke="#f26a35" stroke-width="2.6" stroke-linecap="round"/>
    </svg>`,
    datagrip: `<b class="letter-mark" style="color:#39d98a;letter-spacing:.2px" aria-hidden="true">DG</b>`,
    feishu: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path fill="#00d6b9" d="M8 15.5c8.8-.6 16 2.3 21.4 8.7l-8.6 2.3-3.4 8.2C12.9 29.6 9.5 23 8 15.5Z"/>
      <path fill="#3370ff" d="M29.4 24.2c4.8.9 8.4 3.9 10.6 9.1-6.4-.6-12.4-2.8-18-6.8l7.4-2.3Z"/>
      <path fill="#7f5cff" d="M21.4 8.8c4.7-.6 8.9.8 12.5 4.2-4.6 1.3-8.9 1.2-13-.4l.5-3.8Z"/>
    </svg>`,
    dingtalk: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path fill="#fff" d="M29.5 6 11 26.2h9.1L17 42l19.8-22.8h-9.6L29.5 6Z"/>
    </svg>`,
    slack: `<svg viewBox="0 0 48 48" fill="none" stroke-width="5.2" stroke-linecap="round" aria-hidden="true">
      <path d="M20.5 9.5v11" stroke="#36c5f0"/>
      <path d="M33.5 20.5h-11" stroke="#2eb67d"/>
      <path d="M27.5 38.5v-11" stroke="#e01e5a"/>
      <path d="M14.5 27.5h11" stroke="#ecb22e"/>
    </svg>`,
    telegram: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path fill="#fff" d="M41 8 6 21.6l11.8 4.1L21 38l6-7.3 10 6.3L41 8Z"/>
      <path fill="#b9def7" d="m17.8 25.7 23.2-17.7-15.7 22.5-7.5-4.8Z"/>
    </svg>`,
    spotify: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <circle cx="24" cy="24" r="16" fill="#1ed760"/>
      <path d="M15.5 19.5c6-1.6 12.2-1 17 1.3M16.5 25c5-.9 10-.4 14.4 1.4M17.5 30.2c3.8-.6 7.8-.3 11.4 1.1" fill="none" stroke="#121212" stroke-width="2.8" stroke-linecap="round"/>
    </svg>`,
    netease: `<svg viewBox="0 0 48 48" fill="none" stroke="#fff" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
      <circle cx="24" cy="24" r="15"/>
      <path d="M28.6 14.5v12.8a4.6 4.6 0 1 1-2.6-4.1"/>
      <path d="M28.6 14.5c.4 2.2 1.7 3.6 3.8 4.2"/>
    </svg>`,
    bilibili: `<svg viewBox="0 0 48 48" fill="none" aria-hidden="true">
      <path d="M16.5 9.5 21 16M31.5 9.5 27 16" stroke="#fff" stroke-width="3" stroke-linecap="round"/>
      <rect x="8" y="16" width="32" height="23" rx="7.5" fill="#fff"/>
      <path d="M17.5 24.5 21 28M21 24.5 17.5 28M27 24.5 30.5 28M30.5 24.5 27 28" stroke="#f96d96" stroke-width="2.2" stroke-linecap="round"/>
    </svg>`,
    potplayer: `<svg viewBox="0 0 48 48" fill="none" aria-hidden="true">
      <circle cx="24" cy="24" r="16" stroke="#fff" stroke-width="3.2"/>
      <path d="M20.5 15.5 34 24l-13.5 8.5v-17Z" fill="#fff"/>
    </svg>`,
    weread: `<svg viewBox="0 0 48 48" aria-hidden="true">
      <path fill="#fff" d="M24 14.5c-4.2-3-9-3.4-14-2.4v21.6c5-1 9.8-.6 14 2.4V14.5Z"/>
      <path fill="#dce8ff" d="M24 14.5c4.2-3 9-3.4 14-2.4v21.6c-5-1-9.8-.6-14 2.4V14.5Z"/>
      <path d="M24 14.5v21.6" stroke="#2f6dff" stroke-width="1.6"/>
    </svg>`,
  };

  /* ---------- 模拟数据 ---------- */

  const APPS = [
    {
      id: 'wechat', name: '微信', category: '即时通讯', icon: APP_ICONS.wechat,
      bg: 'linear-gradient(145deg,#33da70,#06b24f)', glow: '#07b453',
      pinned: true, lastUsed: 26,
    },
    {
      id: 'chrome', name: 'Google Chrome', category: '网页浏览', icon: APP_ICONS.chrome,
      bg: '#ffffff', light: true, glow: '#c8d3dc',
      pinned: true, lastUsed: 135,
    },
    {
      id: 'vscode', name: 'VS Code', category: '代码编辑', icon: APP_ICONS.vscode,
      bg: 'linear-gradient(145deg,#2fa9f2,#0c72c4)', glow: '#0f74c4',
      pinned: true, lastUsed: 48,
    },
    {
      id: 'notion', name: 'Notion', category: '笔记与文档', icon: APP_ICONS.notion,
      bg: '#fffefb', light: true, glow: '#c9c4b8',
      pinned: true, lastUsed: 310,
    },
    {
      id: 'figma', name: 'Figma', category: '界面设计', icon: APP_ICONS.figma,
      bg: '#1e1e22', glow: '#0a0a0c',
      pinned: true, lastUsed: 8,
    },
    {
      id: 'feishu', name: '飞书', category: '团队协作', icon: APP_ICONS.feishu,
      bg: '#ffffff', light: true, glow: '#b8c7e6',
      pinned: false, lastUsed: 1520,
    },
    {
      id: 'photoshop', name: 'Adobe Photoshop', category: '图像处理', icon: APP_ICONS.photoshop,
      bg: 'linear-gradient(145deg,#063a63,#001e36)', glow: '#001e36',
      pinned: false, lastUsed: null,
    },
    {
      id: 'illustrator', name: 'Adobe Illustrator', category: '矢量绘图', icon: APP_ICONS.illustrator,
      bg: 'linear-gradient(145deg,#4a1400,#250800)', glow: '#3b1000',
      pinned: false, lastUsed: 4320,
    },
    {
      id: 'premiere', name: 'Adobe Premiere Pro', category: '视频剪辑', icon: APP_ICONS.premiere,
      bg: 'linear-gradient(145deg,#2f1550,#1c0a33)', glow: '#2a0a4a',
      pinned: false, lastUsed: null,
    },
    {
      id: 'blender', name: 'Blender', category: '三维创作', icon: APP_ICONS.blender,
      bg: '#fbfdff', light: true, glow: '#b7c3cd',
      pinned: false, lastUsed: 5760,
    },
    {
      id: 'capcut', name: '剪映', category: '视频剪辑', icon: APP_ICONS.capcut,
      bg: 'linear-gradient(145deg,#23242b,#0e0f13)', glow: '#000000',
      pinned: false, lastUsed: 160,
    },
    {
      id: 'terminal', name: 'Windows Terminal', category: '终端工具', icon: APP_ICONS.terminal,
      bg: 'linear-gradient(160deg,#2c3142,#0f1219)', glow: '#0b0e15',
      pinned: false, lastUsed: 2880,
    },
    {
      id: 'github', name: 'GitHub Desktop', category: '版本控制', icon: APP_ICONS.github,
      bg: 'linear-gradient(145deg,#8a5cf6,#4b2bc4)', glow: '#5b35d5',
      pinned: false, lastUsed: 35,
    },
    {
      id: 'docker', name: 'Docker Desktop', category: '容器管理', icon: APP_ICONS.docker,
      bg: 'linear-gradient(145deg,#2aa9f2,#0f78c7)', glow: '#0f78c7',
      pinned: false, lastUsed: null,
    },
    {
      id: 'postman', name: 'Postman', category: 'API 调试', icon: APP_ICONS.postman,
      bg: 'linear-gradient(145deg,#ff8455,#f25b25)', glow: '#ff6c37',
      pinned: false, lastUsed: 620,
    },
    {
      id: 'datagrip', name: 'DataGrip', category: '数据库', icon: APP_ICONS.datagrip,
      bg: 'linear-gradient(145deg,#1d262b,#0f1519)', glow: '#091310',
      pinned: false, lastUsed: null,
    },
    {
      id: 'dingtalk', name: '钉钉', category: '团队协作', icon: APP_ICONS.dingtalk,
      bg: 'linear-gradient(145deg,#3b9bff,#1668ff)', glow: '#1668ff',
      pinned: false, lastUsed: 780,
    },
    {
      id: 'slack', name: 'Slack', category: '团队协作', icon: APP_ICONS.slack,
      bg: '#ffffff', light: true, glow: '#c9c4b8',
      pinned: false, lastUsed: null,
    },
    {
      id: 'telegram', name: 'Telegram', category: '即时通讯', icon: APP_ICONS.telegram,
      bg: 'linear-gradient(145deg,#3bb9f2,#1c93dc)', glow: '#1c93dc',
      pinned: false, lastUsed: 1440,
    },
    {
      id: 'spotify', name: 'Spotify', category: '音乐流媒体', icon: APP_ICONS.spotify,
      bg: '#161719', glow: '#0a0b0c',
      pinned: false, lastUsed: 3300,
    },
    {
      id: 'netease', name: '网易云音乐', category: '音乐', icon: APP_ICONS.netease,
      bg: 'linear-gradient(145deg,#ff4343,#d8001f)', glow: '#d8001f',
      pinned: false, lastUsed: 1500,
    },
    {
      id: 'bilibili', name: '哔哩哔哩', category: '视频社区', icon: APP_ICONS.bilibili,
      bg: 'linear-gradient(145deg,#ff8cae,#fb5f8c)', glow: '#fb5f8c',
      pinned: false, lastUsed: 200,
    },
    {
      id: 'potplayer', name: 'PotPlayer', category: '本地播放器', icon: APP_ICONS.potplayer,
      bg: 'linear-gradient(145deg,#ffb03f,#f47c12)', glow: '#f47c12',
      pinned: false, lastUsed: null,
    },
    {
      id: 'weread', name: '微信读书', category: '电子书', icon: APP_ICONS.weread,
      bg: 'linear-gradient(145deg,#4a8bff,#2463ea)', glow: '#2463ea',
      pinned: false, lastUsed: 4500,
    },
  ];

  /* ---------- 分组与映射目录模拟数据 ----------
     添加分组时指定映射目录；目录里的快捷方式是应用，
     更深一层的子目录只作为文件夹展示，双击交给系统资源管理器。 */

  const GROUP_COLORS = ['#2f8f7a', '#c76a3d', '#3f7bd6', '#7a63d6', '#c65383', '#b3872f'];

  const GROUPS = [
    {
      id: 'work', name: '工作常用', color: '#1f8f76',
      path: 'D:\\MydeskApps\\工作常用',
      apps: ['wechat', 'chrome', 'vscode', 'notion', 'figma', 'feishu'],
      dirs: [
        { id: 'meeting', name: '会议与汇报', path: 'D:\\MydeskApps\\工作常用\\会议与汇报' },
      ],
    },
    {
      id: 'design', name: '创意设计', color: '#d2673b',
      path: 'D:\\MydeskApps\\创意设计',
      apps: ['figma', 'photoshop', 'illustrator', 'premiere', 'blender', 'capcut', 'notion'],
      dirs: [
        { id: 'assets', name: '设计素材', path: 'D:\\MydeskApps\\创意设计\\设计素材' },
        { id: 'brand', name: '品牌规范', path: 'D:\\MydeskApps\\创意设计\\品牌规范' },
      ],
    },
    {
      id: 'dev', name: '开发工具', color: '#3374d1',
      path: 'D:\\MydeskApps\\开发工具',
      apps: ['vscode', 'terminal', 'github', 'docker', 'postman', 'datagrip'],
      dirs: [
        { id: 'scripts', name: '脚本与配置', path: 'D:\\MydeskApps\\开发工具\\脚本与配置' },
        { id: 'env', name: '环境备份', path: 'D:\\MydeskApps\\开发工具\\环境备份' },
      ],
    },
    {
      id: 'comm', name: '沟通协作', color: '#695ad6',
      path: 'D:\\MydeskApps\\沟通协作',
      apps: ['wechat', 'feishu', 'dingtalk', 'slack', 'telegram', 'notion'],
      dirs: [],
    },
    {
      id: 'media', name: '影音娱乐', color: '#c65383',
      path: 'E:\\MediaApps\\影音娱乐',
      apps: ['spotify', 'netease', 'bilibili', 'potplayer', 'weread'],
      dirs: [
        { id: 'movies', name: '电影与剧集', path: 'E:\\MediaApps\\影音娱乐\\电影与剧集' },
      ],
    },
  ];

  const appById = (id) => APPS.find((app) => app.id === id);
  const getDirectory = (groupId, dirId) => {
    const group = GROUPS.find((item) => item.id === groupId);
    return (group?.dirs || []).find((dir) => dir.id === dirId) || null;
  };

  /* ---------- 状态 ---------- */

  const state = {
    tab: 'apps',
    viewMode: 'list',
    query: '',
    selected: 'work::wechat',
    collapsed: new Set(),
    pinned: false,
  };

  /* ---------- DOM 引用 ---------- */

  const appList = $('#appList');
  const listWrap = $('#listWrap');
  const searchBox = $('#searchBox');
  const searchInput = $('#searchInput');
  const searchClear = $('#searchClear');
  const statusText = $('#statusText');
  const toggleAllBtn = $('#toggleAllBtn');
  const pinToggle = $('#pinToggle');
  const viewToggle = $('#viewToggle');
  const wsSummary = $('#wsSummary');
  const addGroupModal = $('#addGroupModal');
  const addGroupForm = $('#addGroupForm');
  const groupNameInput = $('#groupNameInput');
  const groupDirInput = $('#groupDirInput');
  const addGroupError = $('#addGroupError');
  const tabButtons = $$('.tab[data-tab]');
  const countEls = {
    apps: $('#countApps'),
    favorites: $('#countFavorites'),
    recent: $('#countRecent'),
  };

  /* ---------- 视图数据 ---------- */

  function searchApps(rawQuery) {
    const needle = rawQuery.toLowerCase();
    const matchedGroupIds = new Set(
      GROUPS.filter((group) => group.name.toLowerCase().includes(needle)).map((group) => group.id)
    );

    return APPS.map((app, index) => {
      const name = app.name.toLowerCase();
      const category = app.category.toLowerCase();
      let score = Infinity;

      if (name.startsWith(needle)) score = 0;
      else if (name.includes(needle)) score = 1;
      else if (category.includes(needle)) score = 2;
      else if (GROUPS.some((group) => matchedGroupIds.has(group.id) && group.apps.includes(app.id))) score = 3;

      return { app, index, score };
    })
      .filter((item) => item.score < Infinity)
      .sort((a, b) => a.score - b.score || a.index - b.index)
      .map((item) => item.app);
  }

  function searchDirs(rawQuery) {
    const needle = rawQuery.toLowerCase();
    const results = [];

    GROUPS.forEach((group) => {
      (group.dirs || []).forEach((dir) => {
        const name = dir.name.toLowerCase();
        let score = Infinity;

        if (name.startsWith(needle)) score = 0;
        else if (name.includes(needle)) score = 1;

        if (score < Infinity) results.push({ dir, groupId: group.id, score });
      });
    });

    return results
      .sort((a, b) => a.score - b.score)
      .map(({ dir, groupId }) => ({ ...dir, groupId }));
  }

  function getView() {
    if (state.query) {
      return {
        mode: 'search',
        query: state.query,
        apps: searchApps(state.query),
        dirs: searchDirs(state.query),
      };
    }
    if (state.tab === 'favorites') {
      return { mode: 'favorites', apps: APPS.filter((app) => app.pinned) };
    }
    if (state.tab === 'recent') {
      return {
        mode: 'recent',
        apps: APPS.filter((app) => app.lastUsed != null).sort((a, b) => a.lastUsed - b.lastUsed),
      };
    }
    return { mode: 'apps', apps: [] };
  }

  const rowId = (key) => `row-${key.replace(/[^a-zA-Z0-9_-]/g, '-')}`;

  const appItem = (app, key) => ({ type: 'app', key, app });
  const dirItem = (group, dir) => ({ type: 'dir', key: `${group.id}::dir::${dir.id}`, dir, groupId: group.id });

  function buildSections(view) {
    if (view.mode === 'search') {
      const items = [
        ...view.apps.map((app) => appItem(app, app.id)),
        ...view.dirs.map((dir) => dirItem({ id: dir.groupId }, dir)),
      ];
      return [{
        type: 'flat', tone: '', icon: 'search', title: '搜索结果', hint: 'Esc 清空',
        count: items.length,
        items,
      }];
    }

    if (view.mode === 'favorites') {
      const items = view.apps.map((app) => appItem(app, app.id));
      return [{
        type: 'flat', tone: 'is-fav', icon: 'star', title: '我的收藏', hint: '已固定',
        count: items.length,
        items,
      }];
    }

    if (view.mode === 'recent') {
      const items = view.apps.map((app) => appItem(app, app.id));
      return [{
        type: 'flat', tone: '', icon: 'clock', title: '最近使用', hint: '按时间排序',
        count: items.length,
        items,
      }];
    }

    return GROUPS.map((group) => {
      const collapsed = state.collapsed.has(group.id);
      const dirs = group.dirs || [];
      return {
        type: 'group',
        groupId: group.id,
        title: group.name,
        color: group.color,
        path: group.path,
        count: group.apps.length + dirs.length,
        collapsed,
        items: collapsed
          ? []
          : [
            ...group.apps.map((id) => appItem(appById(id), `${group.id}::${id}`)),
            ...dirs.map((dir) => dirItem(group, dir)),
          ],
      };
    });
  }

  /* ---------- 渲染：列表 ---------- */

  function dirRowHTML(item) {
    const { key, dir, groupId } = item;
    const isSelected = state.selected === key;

    return `
      <div class="app-row dir-row app-item${isSelected ? ' is-selected' : ''}" id="${rowId(key)}" role="option"
        aria-selected="${isSelected}" data-row="${escapeHTML(key)}" data-kind="dir" data-group="${groupId}" data-dir="${dir.id}"
        title="双击用系统资源管理器打开：${escapeHTML(dir.path)}">
        <span class="app-icon dir-icon" aria-hidden="true">${icon('folder-solid', 20)}</span>
        <span class="app-text">
          <span class="app-name">${escapeHTML(dir.name)}</span>
          <span class="app-sub"><span>文件夹</span><i>·</i><span class="sub-extra">资源管理器打开</span></span>
        </span>
        <span class="dir-open" aria-hidden="true">${icon('arrow-up-right', 14)}</span>
      </div>`;
  }

  function rowHTML(item) {
    if (item.type === 'dir') return dirRowHTML(item);

    const { key, app } = item;
    const isSelected = state.selected === key;
    const ago = app.lastUsed != null ? `<i>·</i><span class="sub-extra">${fmtAgo(app.lastUsed)}</span>` : '';
    const starLabel = app.pinned ? '取消固定' : '固定到收藏';

    return `
      <div class="app-row app-item${isSelected ? ' is-selected' : ''}" id="${rowId(key)}" role="option"
        aria-selected="${isSelected}" data-row="${escapeHTML(key)}" data-kind="app" data-app="${app.id}"
        title="双击启动 ${escapeHTML(app.name)}">
        <span class="app-icon${app.light ? ' is-light' : ''}" style="--tile-bg:${app.bg};--tile-glow:${app.glow || '#17352d'}">${app.icon}</span>
        <span class="app-text">
          <span class="app-name">${escapeHTML(app.name)}</span>
          <span class="app-sub"><span>${escapeHTML(app.category)}</span>${ago}</span>
        </span>
        <button class="row-star${app.pinned ? ' is-active' : ''}" type="button" data-star="${app.id}"
          aria-label="${starLabel}" aria-pressed="${app.pinned}" title="${starLabel}">${icon('star', 15)}</button>
      </div>`;
  }

  function dirGridItemHTML(item) {
    const { key, dir, groupId } = item;
    const isSelected = state.selected === key;

    return `
      <div class="grid-item dir-item app-item${isSelected ? ' is-selected' : ''}" id="${rowId(key)}" role="option"
        aria-selected="${isSelected}" data-row="${escapeHTML(key)}" data-kind="dir" data-group="${groupId}" data-dir="${dir.id}"
        title="双击用系统资源管理器打开：${escapeHTML(dir.path)}">
        <span class="grid-icon-wrap">
          <span class="app-icon dir-icon" aria-hidden="true">${icon('folder-solid', 25)}</span>
        </span>
        <span class="grid-name">${escapeHTML(dir.name)}</span>
      </div>`;
  }

  function gridItemHTML(item) {
    if (item.type === 'dir') return dirGridItemHTML(item);

    const { key, app } = item;
    const isSelected = state.selected === key;
    const starLabel = app.pinned ? '取消固定' : '固定到收藏';

    return `
      <div class="grid-item app-item${isSelected ? ' is-selected' : ''}" id="${rowId(key)}" role="option"
        aria-selected="${isSelected}" data-row="${escapeHTML(key)}" data-kind="app" data-app="${app.id}"
        title="双击启动 ${escapeHTML(app.name)}">
        <span class="grid-icon-wrap">
          <span class="app-icon${app.light ? ' is-light' : ''}" style="--tile-bg:${app.bg};--tile-glow:${app.glow || '#17352d'}">${app.icon}</span>
          <button class="grid-star${app.pinned ? ' is-active' : ''}" type="button" data-star="${app.id}"
            aria-label="${starLabel}" aria-pressed="${app.pinned}" title="${starLabel}">${icon('star', 12)}</button>
        </span>
        <span class="grid-name">${escapeHTML(app.name)}</span>
      </div>`;
  }

  function sectionHTML(section) {
    const useGrid = state.viewMode === 'grid';
    const isEmptyGroup = section.type === 'group' && !section.collapsed && section.items.length === 0;
    const bodyClass = `group-body${useGrid && !isEmptyGroup ? ' is-grid' : ''}`;

    let itemsHTML;
    if (isEmptyGroup) {
      itemsHTML = `
        <div class="group-empty">
          <span>目录里还没有快捷方式，放入后会自动显示。</span>
          <button class="group-empty-btn" type="button" data-open-group="${section.groupId}">打开目录</button>
        </div>`;
    } else {
      itemsHTML = useGrid
        ? `<div class="app-grid">${section.items.map(gridItemHTML).join('')}</div>`
        : section.items.map(rowHTML).join('');
    }

    if (section.type === 'group') {
      return `
        <section class="group-block${section.collapsed ? ' is-collapsed' : ''}" data-group="${section.groupId}" style="--group-color:${section.color}">
          <div class="group-head">
            <button class="group-toggle" type="button" data-toggle="${section.groupId}" aria-expanded="${!section.collapsed}" aria-controls="group-body-${section.groupId}" title="分组目录：${escapeHTML(section.path || '')}">
              ${icon('chevron-down', 13, 'caret')}
              <span class="group-dot" aria-hidden="true"></span>
              <span class="group-name">${escapeHTML(section.title)}</span>
              <span class="group-count">(${section.count})</span>
            </button>
            <button class="group-open" type="button" data-open-group="${section.groupId}" aria-label="在资源管理器中打开「${escapeHTML(section.title)}」的映射目录" title="打开分组目录">${icon('folder', 13)}</button>
          </div>
          <div class="${bodyClass}" id="group-body-${section.groupId}"${section.collapsed ? ' hidden' : ''}>${itemsHTML}</div>
        </section>`;
    }

    return `
      <section class="flat-block">
        <div class="section-head${section.tone ? ` ${section.tone}` : ''}">
          ${icon(section.icon, 13)}
          <span>${escapeHTML(section.title)}</span>
          <span class="group-count">(${section.count})</span>
          <span class="section-hint">${escapeHTML(section.hint)}</span>
        </div>
        <div class="${bodyClass}">${itemsHTML}</div>
      </section>`;
  }

  function emptyHTML(view) {
    const content = {
      search: {
        art: 'search',
        title: `没有找到“${view.query}”`,
        desc: '换个关键词试试，或减少一点筛选条件。',
        action: '清空搜索',
        act: 'clear-search',
      },
      favorites: {
        art: 'star',
        title: '收藏夹还是空的',
        desc: '把常用应用固定起来，它们会一直排在这里。',
        action: '去应用列表',
        act: 'go-apps',
      },
      recent: {
        art: 'clock',
        title: '最近还没有启动记录',
        desc: '双击任意应用图标，它就会按时间排进这里。',
        action: '去应用列表',
        act: 'go-apps',
      },
    }[view.mode];

    if (!content) return '';

    return `
      <div class="empty-state">
        <span class="empty-art">${icon(content.art, 22)}</span>
        <h3>${escapeHTML(content.title)}</h3>
        <p>${escapeHTML(content.desc)}</p>
        <button class="empty-action" type="button" data-action="${content.act}">${escapeHTML(content.action)}</button>
      </div>`;
  }

  function listHTML(view, sections) {
    if (view.mode === 'apps') return sections.map(sectionHTML).join('');
    if (!sections[0].items.length) return emptyHTML(view);
    return sections.map(sectionHTML).join('');
  }

  /* ---------- 渲染：主流程 ---------- */

  let lastViewSig = '';

  function viewSignature() {
    return `${state.query ? `search:${state.query}` : `tab:${state.tab}`}|${state.viewMode}`;
  }

  function renderTabs() {
    tabButtons.forEach((button) => {
      const active = !state.query && button.dataset.tab === state.tab;
      button.classList.toggle('is-active', active);
      button.setAttribute('aria-selected', String(active));
    });

    countEls.apps.textContent = String(APPS.length);
    countEls.favorites.textContent = String(APPS.filter((app) => app.pinned).length);
    countEls.recent.textContent = String(APPS.filter((app) => app.lastUsed != null).length);

    const toGrid = state.viewMode === 'list';
    const label = toGrid ? '切换为网格视图' : '切换为列表视图';
    viewToggle.innerHTML = icon(toGrid ? 'grid' : 'list', 15);
    viewToggle.setAttribute('aria-label', label);
    viewToggle.title = label;
  }

  function renderStatus(view, shownCount) {
    if (view.mode === 'search') {
      statusText.textContent = `找到 ${shownCount} 个结果`;
    } else if (view.mode === 'favorites') {
      statusText.textContent = shownCount ? `已固定 ${shownCount} 个应用` : '还没有固定应用';
    } else if (view.mode === 'recent') {
      statusText.textContent = '按最近启动时间排序';
    } else {
      statusText.textContent = '本地已保存 · 双击启动';
    }
  }

  function render() {
    const view = getView();
    const sections = buildSections(view);
    const allItems = sections.flatMap((section) => section.items);
    const keys = allItems.map((item) => item.key);

    if (!keys.includes(state.selected)) {
      state.selected = keys[0] || null;
    }

    renderTabs();
    renderStatus(view, allItems.length);
    wsSummary.textContent = `${APPS.length} 个应用 · ${GROUPS.length} 个分组`;

    const sig = viewSignature();
    const contextChanged = sig !== lastViewSig;

    appList.innerHTML = listHTML(view, sections);
    appList.setAttribute('aria-label', state.viewMode === 'grid' ? '应用网格' : '应用列表');

    if (state.selected) {
      appList.setAttribute('aria-activedescendant', rowId(state.selected));
    } else {
      appList.removeAttribute('aria-activedescendant');
    }

    const isAppsTab = !state.query && state.tab === 'apps';
    toggleAllBtn.hidden = !isAppsTab;
    if (isAppsTab) {
      const allCollapsed = GROUPS.every((group) => state.collapsed.has(group.id));
      toggleAllBtn.textContent = allCollapsed ? '展开全部分组' : '折叠全部分组';
    }

    if (contextChanged) {
      lastViewSig = sig;
      listWrap.scrollTop = 0;
    } else if (state.selected) {
      document.getElementById(rowId(state.selected))?.scrollIntoView({ block: 'nearest' });
    }

    syncSearchUI();
  }

  /* ---------- 选择与分组 ---------- */

  function syncSearchUI() {
    const hasValue = searchInput.value.length > 0;
    searchBox.classList.toggle('has-value', hasValue);
    searchClear.hidden = !hasValue;
  }

  function syncSelection(scroll = false) {
    $$('.app-item', appList).forEach((item) => {
      const selected = item.dataset.row === state.selected;
      item.classList.toggle('is-selected', selected);
      item.setAttribute('aria-selected', String(selected));
    });

    if (state.selected) {
      appList.setAttribute('aria-activedescendant', rowId(state.selected));
      if (scroll) {
        document.getElementById(rowId(state.selected))?.scrollIntoView({ block: 'nearest' });
      }
    } else {
      appList.removeAttribute('aria-activedescendant');
    }
  }

  function selectRow(key, scroll = false) {
    if (!key) return;
    state.selected = key;
    syncSelection(scroll);
  }

  function selectedApp() {
    if (!state.selected) return null;
    const appId = state.selected.includes('::') ? state.selected.split('::')[1] : state.selected;
    return appById(appId) || null;
  }

  function selectedDirectory() {
    if (!state.selected || !state.selected.includes('::dir::')) return null;
    const [groupId, dirId] = state.selected.split('::dir::');
    return getDirectory(groupId, dirId);
  }

  function currentRowKeys() {
    return $$('.app-item', appList).map((item) => item.dataset.row);
  }

  function toggleGroup(groupId) {
    if (state.collapsed.has(groupId)) state.collapsed.delete(groupId);
    else state.collapsed.add(groupId);
    render();
  }

  function toggleAllGroups() {
    const allCollapsed = GROUPS.every((group) => state.collapsed.has(group.id));
    if (allCollapsed) state.collapsed.clear();
    else GROUPS.forEach((group) => state.collapsed.add(group.id));
    render();
  }

  /* ---------- 交互：标签、搜索、视图切换 ---------- */

  function clearSearch() {
    searchInput.value = '';
    state.query = '';
    syncSearchUI();
  }

  function selectTab(tab) {
    if (state.tab === tab && !state.query) return;
    clearSearch();
    state.tab = tab;
    state.selected = null;
    render();
  }

  function goAppsTab() {
    clearSearch();
    state.tab = 'apps';
    state.selected = null;
    render();
    appList.focus({ preventScroll: true });
  }

  searchInput.addEventListener('input', () => {
    state.query = searchInput.value.trim();
    render();
  });

  searchInput.addEventListener('keydown', (event) => {
    if (event.key === 'ArrowDown') {
      event.preventDefault();
      appList.focus({ preventScroll: true });
    }
  });

  searchClear.addEventListener('click', (event) => {
    event.preventDefault();
    event.stopPropagation();
    clearSearch();
    render();
    searchInput.focus();
  });

  /* ---------- 交互：固定与启动 ---------- */

  function togglePin(appId) {
    const app = appById(appId);
    if (!app) return;

    app.pinned = !app.pinned;
    render();
  }

  function launchApp(appId) {
    const app = appById(appId);
    if (!app) return;

    app.lastUsed = 0;
    render();
  }

  /* ---------- 交互：用系统资源管理器打开目录 ---------- */

  function openDirectory(dir) {
    if (!dir) return;
  }

  function openGroupDirectory(groupId) {
    const group = GROUPS.find((item) => item.id === groupId);
    if (!group) return;
  }

  /* ---------- 交互：添加分组 ---------- */

  let modalTimer = 0;

  function clearGroupError() {
    addGroupError.hidden = true;
    addGroupError.textContent = '';
  }

  function showGroupError(message, input) {
    addGroupError.textContent = message;
    addGroupError.hidden = false;
    input?.focus();
  }

  function resetAddGroupForm() {
    addGroupForm.reset();
    clearGroupError();
  }

  function openAddGroupModal() {
    resetAddGroupForm();
    addGroupModal.classList.add('is-open');
    addGroupModal.setAttribute('aria-hidden', 'false');

    window.clearTimeout(modalTimer);
    modalTimer = window.setTimeout(() => {
      groupNameInput.focus({ preventScroll: true });
    }, 200);
  }

  function closeAddGroupModal() {
    addGroupModal.classList.remove('is-open');
    addGroupModal.setAttribute('aria-hidden', 'true');
    window.clearTimeout(modalTimer);
  }

  function pickMockDirectory() {
    const rawName = groupNameInput.value.trim() || '新分组';
    const safeName = rawName.replace(/[\\/:*?"<>|]/g, '').trim() || '新分组';
    groupDirInput.value = `D:\\MyGroups\\${safeName}`;
    clearGroupError();
    groupDirInput.focus();
    groupDirInput.select();
  }

  function submitAddGroup() {
    const name = groupNameInput.value.trim().replace(/\s+/g, ' ');
    const dir = groupDirInput.value.trim().replace(/^"(.*)"$/, '$1');

    if (!name) {
      showGroupError('请填写分组名称。', groupNameInput);
      return;
    }
    if (GROUPS.some((group) => group.name.toLowerCase() === name.toLowerCase())) {
      showGroupError('已经有同名分组了，换一个名称试试。', groupNameInput);
      return;
    }
    if (!dir) {
      showGroupError('请选择或填写这个分组的映射目录。', groupDirInput);
      return;
    }

    const group = {
      id: `custom-${Date.now().toString(36)}`,
      name,
      color: GROUP_COLORS[GROUPS.length % GROUP_COLORS.length],
      path: dir,
      apps: [],
      dirs: [],
    };
    GROUPS.push(group);
    state.collapsed.delete(group.id);

    clearSearch();
    state.tab = 'apps';
    state.selected = null;
    closeAddGroupModal();
    render();

    document.querySelector(`.group-block[data-group="${group.id}"]`)?.scrollIntoView({ block: 'start' });
  }

  addGroupForm.addEventListener('submit', (event) => {
    event.preventDefault();
    submitAddGroup();
  });

  groupNameInput.addEventListener('input', clearGroupError);
  groupDirInput.addEventListener('input', clearGroupError);

  /* ---------- 交互：窗口置顶 ---------- */

  viewToggle.addEventListener('click', () => {
    state.viewMode = state.viewMode === 'list' ? 'grid' : 'list';
    render();
    syncSelection(true);
  });

  pinToggle.addEventListener('click', () => {
    state.pinned = !state.pinned;
    pinToggle.classList.toggle('is-active', state.pinned);
    pinToggle.setAttribute('aria-pressed', String(state.pinned));
    pinToggle.title = state.pinned ? '取消置顶' : '窗口置顶';
  });

  /* ---------- 事件委托 ---------- */

  function handleAction(action) {
    switch (action) {
      case 'open-add-group':
        openAddGroupModal();
        break;
      case 'pick-directory':
        pickMockDirectory();
        break;
      case 'toggle-all':
        toggleAllGroups();
        break;
      case 'clear-search':
        clearSearch();
        render();
        searchInput.focus();
        break;
      case 'go-apps':
        goAppsTab();
        break;
      default:
        break;
    }
  }

  document.addEventListener('click', (event) => {
    const starButton = event.target.closest('[data-star]');
    if (starButton) {
      event.stopPropagation();
      togglePin(starButton.dataset.star);
      return;
    }

    const closeModalButton = event.target.closest('[data-close-modal]');
    if (closeModalButton) {
      closeAddGroupModal();
      return;
    }

    const actionButton = event.target.closest('[data-action]');
    if (actionButton) {
      handleAction(actionButton.dataset.action);
      return;
    }

    const tabButton = event.target.closest('.tab[data-tab]');
    if (tabButton) {
      selectTab(tabButton.dataset.tab);
      return;
    }

    const groupOpenButton = event.target.closest('[data-open-group]');
    if (groupOpenButton) {
      openGroupDirectory(groupOpenButton.dataset.openGroup);
      return;
    }

    const groupToggle = event.target.closest('[data-toggle]');
    if (groupToggle) {
      toggleGroup(groupToggle.dataset.toggle);
      return;
    }

    const row = event.target.closest('.app-item[data-row]');
    if (row) {
      selectRow(row.dataset.row);
      appList.focus({ preventScroll: true });
      return;
    }
  });

  appList.addEventListener('dblclick', (event) => {
    if (event.target.closest('[data-star]')) return;
    const row = event.target.closest('.app-item[data-row]');
    if (!row) return;

    state.selected = row.dataset.row;

    if (row.dataset.kind === 'dir') {
      const dir = getDirectory(row.dataset.group, row.dataset.dir);
      if (dir) openDirectory(dir);
      return;
    }

    const app = appById(row.dataset.app);
    if (app) launchApp(app.id);
  });

  appList.addEventListener('keydown', (event) => {
    const keys = currentRowKeys();
    if (!keys.length) return;

    const index = keys.indexOf(state.selected);
    let nextKey = null;

    if (event.key === 'ArrowDown') nextKey = keys[Math.min(index + 1, keys.length - 1)];
    else if (event.key === 'ArrowUp') nextKey = keys[Math.max(index - 1, 0)];
    else if (state.viewMode === 'grid' && event.key === 'ArrowLeft') nextKey = keys[Math.max(index - 1, 0)];
    else if (state.viewMode === 'grid' && event.key === 'ArrowRight') nextKey = keys[Math.min(index + 1, keys.length - 1)];
    else if (event.key === 'Home') nextKey = keys[0];
    else if (event.key === 'End') nextKey = keys[keys.length - 1];
    else if (event.key === 'Enter') {
      event.preventDefault();
      const app = selectedApp();
      if (app) {
        launchApp(app.id);
        return;
      }
      const dir = selectedDirectory();
      if (dir) openDirectory(dir);
      return;
    } else {
      return;
    }

    if (nextKey) {
      event.preventDefault();
      selectRow(nextKey, true);
    }
  });

  document.addEventListener('keydown', (event) => {
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === 'k') {
      event.preventDefault();
      if (addGroupModal.classList.contains('is-open')) closeAddGroupModal();
      searchInput.focus();
      searchInput.select();
      return;
    }

    if (event.key === 'Escape') {
      if (addGroupModal.classList.contains('is-open')) {
        closeAddGroupModal();
        return;
      }
      if (state.query || searchInput.value) {
        clearSearch();
        render();
        searchInput.blur();
        appList.focus({ preventScroll: true });
      }
    }
  });

  /* ---------- 初始化 ---------- */

  syncSearchUI();
  render();
})();
