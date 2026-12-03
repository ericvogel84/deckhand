/*
 * deckhand settings page logic (T-015) and setup page helpers (T-022b).
 *
 * Pure functions only: no DOM, no network, no Home Assistant access. Loaded by
 * the browser as a plain <script> (window.DeckSettings) and by the Node tests
 * with require(). The title and validation rules mirror lib/deck_core so the
 * page agrees with the device and with what the deck draws.
 */
(function () {
  'use strict';

  /* Same order and labels as the settings page offers. */
  var KINDS = [
    { kind: 'none', label: 'Empty' },
    { kind: 'sensor', label: 'Sensor (shows value)' },
    { kind: 'light', label: 'Light (toggle)' },
    { kind: 'lock', label: 'Lock (press twice to unlock)' },
    { kind: 'media_prev', label: 'Media: previous' },
    { kind: 'media_play_pause', label: 'Media: play/pause' },
    { kind: 'media_next', label: 'Media: next' },
    { kind: 'media_vol_down', label: 'Media: volume down' },
    { kind: 'media_vol_up', label: 'Media: volume up' }
  ];

  var MEDIA_DOMAIN = 'media_player';
  var TITLE_MAX = 9;   /* key_view.c TITLE_DEFAULT_MAX */
  var LABEL_MAX = 15;  /* CFG_LABEL_MAX minus the NUL */
  var SEARCH_DEFAULT_LIMIT = 50;

  function trimText(text) {
    return text == null ? '' : String(text).replace(/^\s+|\s+$/g, '');
  }

  /* Uppercase ASCII only, like key_view.c (not locale aware). */
  function upperAscii(text) {
    return text.replace(/[a-z]/g, function (ch) {
      return ch.toUpperCase();
    });
  }

  function domainForKind(kind) {
    switch (kind) {
    case 'sensor':
      return 'sensor';
    case 'light':
      return 'light';
    case 'lock':
      return 'lock';
    case 'media_prev':
    case 'media_play_pause':
    case 'media_next':
    case 'media_vol_down':
    case 'media_vol_up':
      return MEDIA_DOMAIN;
    default:
      return '';
    }
  }

  /*
   * Lines of "<entity id>\t<friendly name>" in, entity objects out. Lines
   * without a tab or without a usable id are skipped; an empty name falls back
   * to the id.
   */
  function parseEntities(text) {
    var entities = [];
    var lines = (text == null ? '' : String(text)).split('\n');

    for (var i = 0; i < lines.length; i++) {
      var line = lines[i];
      var tab = line.indexOf('\t');

      if (tab < 0) {
        continue;
      }

      var id = trimText(line.slice(0, tab));
      var name = trimText(line.slice(tab + 1));
      var dot = id.indexOf('.');

      if (dot < 1) {
        continue;
      }
      if (name === '') {
        name = id;
      }
      entities.push({ id: id, name: name, domain: id.slice(0, dot) });
    }
    return entities;
  }

  /*
   * Entities of the given domain (any when domain is ''), where every word of
   * the query appears in name + ' ' + id, case-insensitively. Names that start
   * with the whole query come first; otherwise the input order is kept.
   */
  function searchEntities(entities, query, domain, limit) {
    var list = entities == null ? [] : entities;
    var max = typeof limit === 'number' && limit >= 0 ? Math.floor(limit) : SEARCH_DEFAULT_LIMIT;
    var text = trimText(query);
    var needle = text.toLowerCase();
    var words = needle === '' ? [] : needle.split(/\s+/);
    var matches = [];

    for (var i = 0; i < list.length; i++) {
      var entity = list[i];

      if (entity == null) {
        continue;
      }
      if (domain && entity.domain !== domain) {
        continue;
      }

      var haystack = (entity.name + ' ' + entity.id).toLowerCase();
      var hit = true;

      for (var w = 0; w < words.length; w++) {
        if (haystack.indexOf(words[w]) < 0) {
          hit = false;
          break;
        }
      }
      if (!hit) {
        continue;
      }

      var rank = entity.name.toLowerCase().indexOf(needle) === 0 ? 0 : 1;

      matches.push({ rank: rank, entity: entity });
    }

    matches.sort(function (a, b) {
      return a.rank - b.rank;
    });

    var result = [];

    for (var m = 0; m < matches.length && result.length < max; m++) {
      result.push(matches[m].entity);
    }
    return result;
  }

  /*
   * What to search for when the Entity box is focused. The box holds the saved
   * entity id, so searching it would match only that one; an empty query lists
   * the key's whole domain instead. Any other text is searched as typed.
   */
  function suggestQuery(text, currentId) {
    var typed = trimText(text);

    if (typed === trimText(currentId)) {
      return '';
    }
    return typed;
  }

  /* key_view.c build_title without a label: the default title for the kind. */
  function defaultTitle(key) {
    switch (key.kind) {
    case 'sensor':
    case 'light':
    case 'lock': {
      var id = trimText(key.entity_id);

      if (id === '') {
        return '';
      }

      var dot = id.lastIndexOf('.');
      var name = dot < 0 ? id : id.slice(dot + 1);

      return upperAscii(name.slice(0, TITLE_MAX));
    }
    case 'media_prev':
      return '|<<';
    case 'media_play_pause':
      return 'PLAY';
    case 'media_next':
      return '>>|';
    case 'media_vol_down':
      return 'VOL -';
    case 'media_vol_up':
      return 'VOL +';
    default:
      return '';
    }
  }

  function tileTitle(key) {
    if (key == null) {
      return '';
    }

    var label = trimText(key.label);

    if (label !== '') {
      return label.slice(0, LABEL_MAX);
    }
    return defaultTitle(key);
  }

  /* null when the key can be saved, else the problem to show. */
  function validateKey(key) {
    if (key == null || key.kind === 'none' || key.kind == null || key.kind === '') {
      return null;
    }

    var entity = trimText(key.entity_id);

    if (entity === '') {
      return 'Pick an entity';
    }

    var domain = domainForKind(key.kind);

    if (domain !== '' && entity.indexOf(domain + '.') !== 0) {
      return 'Pick a ' + domain + ' entity';
    }
    if (trimText(key.label).length > LABEL_MAX) {
      return 'Label is too long (15 max)';
    }
    return null;
  }

  /*
   * The POST /api/config body: everything trimmed, secrets only when typed
   * (they are write-only), empty keys reduced to just their kind.
   */
  function buildSavePayload(form) {
    var source = form == null ? {} : form;
    var keys = Array.isArray(source.keys) ? source.keys : [];
    var payload = {
      ha_url: trimText(source.ha_url),
      wifi_ssid: trimText(source.wifi_ssid)
    };
    var token = trimText(source.ha_token);
    var password = trimText(source.wifi_password);
    var theme = trimText(source.theme);

    if (token !== '') {
      payload.ha_token = token;
    }
    if (password !== '') {
      payload.wifi_password = password;
    }
    if (theme === 'north-woods' || theme === 'riso-paper' || theme === 'auto') {
      payload.theme = theme;
    }

    payload.keys = [];
    for (var i = 0; i < keys.length; i++) {
      var key = keys[i] == null ? {} : keys[i];

      if (key.kind == null || key.kind === '' || key.kind === 'none') {
        payload.keys.push({ kind: 'none' });
      } else {
        payload.keys.push({
          kind: key.kind,
          entity_id: trimText(key.entity_id),
          label: trimText(key.label)
        });
      }
    }
    return payload;
  }

  /*
   * The POST /api/press body: no label, the entity trimmed, confirm explicit.
   * confirm is true only when the user agreed to unlock.
   */
  function pressPayload(key, confirm) {
    var source = key == null ? {} : key;

    return {
      kind: source.kind,
      entity_id: trimText(source.entity_id),
      confirm: !!confirm
    };
  }

  /* True when a key press would actually ask Home Assistant to do something. */
  function canPress(key) {
    if (key == null || key.kind == null || key.kind === '' || key.kind === 'none' ||
        key.kind === 'sensor') {
      return false;
    }
    return validateKey(key) === null;
  }

  /* A key reduced to what matters: kind plus, unless empty, trimmed text. */
  function comparableKey(key) {
    var source = key == null ? {} : key;
    var kind = source.kind == null || source.kind === '' ? 'none' : source.kind;

    if (kind === 'none') {
      return { kind: 'none' };
    }
    return { kind: kind, entity_id: trimText(source.entity_id), label: trimText(source.label) };
  }

  /* True when the form differs from the last saved/loaded config. */
  function isDirty(saved, form) {
    var base = saved == null ? {} : saved;
    var draft = form == null ? {} : form;

    if (trimText(base.ha_url) !== trimText(draft.ha_url)) {
      return true;
    }
    if (trimText(base.wifi_ssid) !== trimText(draft.wifi_ssid)) {
      return true;
    }

    /* A missing theme means the default, so an old config does not look dirty. */
    var savedTheme = trimText(base.theme) === '' ? 'riso-paper' : trimText(base.theme);
    var draftTheme = trimText(draft.theme) === '' ? 'riso-paper' : trimText(draft.theme);

    if (savedTheme !== draftTheme) {
      return true;
    }
    /* Secrets are write-only: any text typed here is a change. */
    if (trimText(draft.ha_token) !== '') {
      return true;
    }
    if (trimText(draft.wifi_password) !== '') {
      return true;
    }

    var savedKeys = Array.isArray(base.keys) ? base.keys : [];
    var formKeys = Array.isArray(draft.keys) ? draft.keys : [];
    var count = Math.max(savedKeys.length, formKeys.length);

    for (var i = 0; i < count; i++) {
      var before = comparableKey(savedKeys[i]);
      var after = comparableKey(formKeys[i]);

      if (before.kind !== after.kind) {
        return true;
      }
      if (before.kind !== 'none' &&
          (before.entity_id !== after.entity_id || before.label !== after.label)) {
        return true;
      }
    }
    return false;
  }

  /* Wi-Fi signal strength as 1-4 bars; 0 when the scan gave no number. */
  function signalBars(rssi) {
    if (typeof rssi !== 'number' || !isFinite(rssi)) {
      return 0;
    }
    if (rssi >= -55) {
      return 4;
    }
    if (rssi >= -67) {
      return 3;
    }
    if (rssi >= -75) {
      return 2;
    }
    return 1;
  }

  /*
   * The POST /api/config body from the setup page: no keys (the device keeps
   * them), secrets only when typed. saved is the GET /api/config object, which
   * only says whether a secret is stored, never its text.
   */
  function setupPayload(form, saved) {
    var source = form == null ? {} : form;
    var config = saved == null ? {} : saved;
    var ssid = trimText(source.ssid);
    var url = trimText(source.ha_url);
    var password = source.password == null ? '' : String(source.password);
    var token = trimText(source.ha_token);

    if (ssid === '') {
      return { ok: false, error: 'Pick a Wi-Fi network' };
    }
    if (url.indexOf('http://') !== 0 && url.indexOf('https://') !== 0) {
      return { ok: false, error: 'Home Assistant URL must start with http:// or https://' };
    }

    /* "" means keep the password in the API, so only a blank on the same network may skip it. */
    var keepPassword = ssid === trimText(config.wifi_ssid) && config.wifi_password_set === true;

    if (!!source.secure && trimText(password) === '' && !keepPassword) {
      return { ok: false, error: 'Enter the Wi-Fi password' };
    }
    if (token === '' && config.ha_token_set !== true) {
      return { ok: false, error: 'Enter a Home Assistant token' };
    }

    var body = { wifi_ssid: ssid, ha_url: url };

    if (password !== '') {
      body.wifi_password = password;
    }
    if (token !== '') {
      body.ha_token = token;
    }
    return { ok: true, body: body };
  }

  var api = {
    KINDS: KINDS,
    domainForKind: domainForKind,
    parseEntities: parseEntities,
    searchEntities: searchEntities,
    suggestQuery: suggestQuery,
    tileTitle: tileTitle,
    validateKey: validateKey,
    buildSavePayload: buildSavePayload,
    canPress: canPress,
    pressPayload: pressPayload,
    isDirty: isDirty,
    signalBars: signalBars,
    setupPayload: setupPayload
  };

  if (typeof module === 'object' && module !== null && module.exports) {
    module.exports = api;
  }
  if (typeof window !== 'undefined') {
    window.DeckSettings = api;
  }
})();
