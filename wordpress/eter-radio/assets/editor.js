/* Éter Radio: the eight blocks in the block editor (server-side rendered preview with a settings panel). */
(function (wp) {
    'use strict';
    var el = wp.element.createElement;
    var Fragment = wp.element.Fragment;
    var ServerSideRender = wp.serverSideRender;
    var InspectorControls = wp.blockEditor.InspectorControls;
    var useBlockProps = wp.blockEditor.useBlockProps;
    var C = wp.components;
    var L = window.eterRadioEditor || {};

    function icon(path) {
        return el('svg', { viewBox: '0 0 24 24', xmlns: 'http://www.w3.org/2000/svg' }, el('path', { d: path }));
    }
    var icons = {
        now: icon('M12 3v10.55A4 4 0 1 0 14 17V7h4V3h-6z'),
        next: icon('M3 6h12v2H3zm0 5h12v2H3zm0 5h8v2H3zm14-6v8l5-4z'),
        requested: icon('M12 21.35l-1.45-1.32C5.4 15.36 2 12.28 2 8.5 2 5.42 4.42 3 7.5 3c1.74 0 3.41.81 4.5 2.09C13.09 3.81 14.76 3 16.5 3 19.58 3 22 5.42 22 8.5c0 3.78-3.4 6.86-8.55 11.54L12 21.35z'),
        streaminfo: icon('M16 11c1.66 0 2.99-1.34 2.99-3S17.66 5 16 5s-3 1.34-3 3 1.34 3 3 3zm-8 0c1.66 0 2.99-1.34 2.99-3S9.66 5 8 5 5 6.34 5 8s1.34 3 3 3zm0 2c-2.33 0-7 1.17-7 3.5V19h14v-2.5c0-2.33-4.67-3.5-7-3.5zm8 0c-.29 0-.62.02-.97.05 1.16.84 1.97 1.97 1.97 3.45V19h6v-2.5c0-2.33-4.67-3.5-7-3.5z'),
        chat: icon('M20 2H4c-1.1 0-2 .9-2 2v18l4-4h14c1.1 0 2-.9 2-2V4c0-1.1-.9-2-2-2zm0 14H5.17L4 17.17V4h16v12z'),
        recent: icon('M13 3a9 9 0 0 0-9 9H1l3.89 3.89.07.14L9 12H6c0-3.87 3.13-7 7-7s7 3.13 7 7-3.13 7-7 7c-1.93 0-3.68-.79-4.94-2.06l-1.42 1.42A8.954 8.954 0 0 0 13 21a9 9 0 0 0 0-18zm-1 5v5l4.28 2.54.72-1.21-3.5-2.08V8H12z'),
        top: icon('M7 21h10v-2h-4v-3.1A5 5 0 0 0 17 11V4h2V2H5v2h2v7a5 5 0 0 0 4 4.9V19H7v2zm2-10V4h6v7a3 3 0 0 1-6 0z'),
        request: icon('M15.5 14h-.79l-.28-.27A6.47 6.47 0 0 0 16 9.5 6.5 6.5 0 1 0 9.5 16c1.61 0 3.09-.59 4.23-1.57l.27.28v.79l5 4.99L20.49 19l-4.99-5zm-6 0C7.01 14 5 11.99 5 9.5S7.01 5 9.5 5 14 7.01 14 9.5 11.99 14 9.5 14z')
    };

    function block(name, title, description, iconEl, controls) {
        wp.blocks.registerBlockType(name, {
            apiVersion: 2,
            title: title,
            description: description,
            icon: iconEl,
            category: 'widgets',
            keywords: ['radio', 'eter', 'éter'],
            supports: { html: false },
            edit: function (props) {
                var a = props.attributes, set = props.setAttributes;
                return el(Fragment, null,
                    el(InspectorControls, null,
                        el(C.PanelBody, { title: title, initialOpen: true },
                            el(C.ToggleControl, { label: L.showHeading, checked: a.showHeading !== false, onChange: function (v) { set({ showHeading: v }); } }),
                            a.showHeading !== false
                                ? el(C.TextControl, { label: L.heading, value: a.heading, onChange: function (v) { set({ heading: v }); } })
                                : null,
                            controls ? controls(a, set) : null)),
                    el('div', useBlockProps(), el(ServerSideRender, { block: name, attributes: a })));
            },
            save: function () { return null; }
        });
    }

    block('eter/now-playing', L.now, L.nowDesc, icons.now, function (a, set) {
        return el(C.ToggleControl, { label: L.showProgress, checked: a.showProgress, onChange: function (v) { set({ showProgress: v }); } });
    });
    block('eter/up-next', L.next, L.nextDesc, icons.next, function (a, set) {
        return el(Fragment, null,
            el(C.RangeControl, { label: L.count, value: a.count, min: 1, max: 20, onChange: function (v) { set({ count: v }); } }),
            el(C.ToggleControl, { label: L.showTimes, checked: a.showTimes, onChange: function (v) { set({ showTimes: v }); } }));
    });
    block('eter/stream-info', L.streamInfo, L.streamInfoDesc, icons.streaminfo, function (a, set) {
        return el(Fragment, null,
            el(C.ToggleControl, { label: L.showBitrate, checked: a.showBitrate, onChange: function (v) { set({ showBitrate: v }); } }),
            el(C.ToggleControl, { label: L.showPeak, checked: a.showPeak, onChange: function (v) { set({ showPeak: v }); } }),
            el(C.ToggleControl, { label: L.showStats, checked: a.showStats, onChange: function (v) { set({ showStats: v }); } }),
            el(C.ToggleControl, { label: L.showPlayers, checked: a.showPlayers, onChange: function (v) { set({ showPlayers: v }); } }));
    });
    block('eter/chat', L.chat, L.chatDesc, icons.chat, function (a, set) {
        return el(C.RangeControl, { label: L.height, value: a.height, min: 0, max: 1000, step: 20, onChange: function (v) { set({ height: v }); } });
    });
    block('eter/recently-played', L.recent, L.recentDesc, icons.recent, function (a, set) {
        return el(Fragment, null,
            el(C.RangeControl, { label: L.count, value: a.count, min: 1, max: 20, onChange: function (v) { set({ count: v }); } }),
            el(C.ToggleControl, { label: L.showTimes, checked: a.showTimes, onChange: function (v) { set({ showTimes: v }); } }));
    });
    block('eter/most-played', L.top, L.topDesc, icons.top, function (a, set) {
        return el(Fragment, null,
            el(C.SelectControl, { label: L.period, value: a.period, options: [
                { label: L.day, value: 'day' }, { label: L.week, value: 'week' }, { label: L.month, value: 'month' }],
                onChange: function (v) { set({ period: v }); } }),
            el(C.RangeControl, { label: L.count, value: a.count, min: 1, max: 20, onChange: function (v) { set({ count: v }); } }),
            el(C.ToggleControl, { label: L.showPlays, checked: a.showPlays, onChange: function (v) { set({ showPlays: v }); } }));
    });
    block('eter/most-requested', L.requested, L.requestedDesc, icons.requested, function (a, set) {
        return el(Fragment, null,
            el(C.SelectControl, { label: L.period, value: a.period, options: [
                { label: L.day, value: 'day' }, { label: L.week, value: 'week' }, { label: L.month, value: 'month' }, { label: L.allTime, value: 'all' }],
                onChange: function (v) { set({ period: v }); } }),
            el(C.RangeControl, { label: L.count, value: a.count, min: 1, max: 20, onChange: function (v) { set({ count: v }); } }),
            el(C.ToggleControl, { label: L.showCounts, checked: a.showCounts, onChange: function (v) { set({ showCounts: v }); } }));
    });
    block('eter/request', L.request, L.requestDesc, icons.request, null);
})(window.wp);
