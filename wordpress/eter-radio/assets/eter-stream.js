/* Éter Radio stream player: play / stop, volume, artist and title, and a live audio spectrum with speaker cabinets.
   The markup and the class names (.eter-sp-*) are in includes/class-stream.php
   and assets/eter-stream.css. */
(function () {
	'use strict';

	if ( typeof eterStream === 'undefined' ) {
		return;
	}

	var cfg = eterStream;
	var prefersReducedMotion = window.matchMedia && window.matchMedia( '(prefers-reduced-motion: reduce)' ).matches;

	function initPlayer( root ) {
		var audio = null;
		var audioCtx = null;
		var analyser = null;
		var sourceNode = null;
		var dataArray = null;
		var rafId = null;
		var isPlaying = false;
		var isOnline = false;
		var isConnecting = false;
		var realDataZeroFrames = 0;
		var realDataNonZeroFrames = 0;
		var ringPeaks = { bass: 0, mid: 0, treble: 0 };
		var RING_GAIN = 1.3;
		var RING_CURVE = 0.65; // < 1 boosts quiet signals; kept moderate so typical levels don't saturate to max
		var RING_DECAY = 0.05; // per animation frame; fast attack, controlled release
		var usingFallbackVisual = false;
		var fallbackPhase = 0;
		var hasStartedPlaying = false;

		var playBtn = root.querySelector( '.eter-sp-play-btn' );
		var popoutBtn = root.querySelector( '.eter-sp-popout-btn' );
		var iconPlay = root.querySelector( '.eter-sp-icon-play' );
		var iconStop = root.querySelector( '.eter-sp-icon-stop' );
		var statusDot = root.querySelector( '.eter-sp-status-dot' );
		var statusLabel = root.querySelector( '.eter-sp-status-label' );
		var artistEl = root.querySelector( '.eter-sp-artist' );
		var titleEl = root.querySelector( '.eter-sp-title' );
		var volumeSlider = root.querySelector( '.eter-sp-volume-slider' );
		var canvas = root.querySelector( '.eter-sp-visualizer' );
		var ctx2d = canvas ? canvas.getContext( '2d' ) : null;

		var stage = root.closest ? root.closest( '.eter-sp-stage' ) : null;
		var wooferEls = stage ? stage.querySelectorAll( '.eter-sp-driver--woofer' ) : [];
		var midEls = stage ? stage.querySelectorAll( '.eter-sp-driver--mid' ) : [];
		var bassRingEls = stage ? stage.querySelectorAll( '.eter-sp-ring--bass' ) : [];
		var midRingEls = stage ? stage.querySelectorAll( '.eter-sp-ring--mid' ) : [];
		var trebleRingEls = stage ? stage.querySelectorAll( '.eter-sp-ring--treble' ) : [];

		var savedVolume = parseInt( window.localStorage ? window.localStorage.getItem( 'eterStreamVolume' ) : '', 10 );
		if ( isNaN( savedVolume ) || savedVolume < 0 || savedVolume > 100 ) {
			savedVolume = 80;
		}
		if ( volumeSlider ) {
			volumeSlider.value = savedVolume;
		}

		var speakerEls = stage ? stage.querySelectorAll( '.eter-sp-speaker' ) : [];

		function matchSpeakerHeight() {
			if ( !speakerEls.length ) {
				return;
			}
			var h = root.getBoundingClientRect().height;
			if ( h < 1 ) {
				return;
			}
			for ( var i = 0; i < speakerEls.length; i++ ) {
				speakerEls[ i ].style.height = h + 'px';
			}
		}

		function resizeCanvas() {
			if ( !canvas ) {
				return;
			}
			var dpr = window.devicePixelRatio || 1;
			var rect = root.getBoundingClientRect();
			canvas.width = rect.width * dpr;
			canvas.height = rect.height * dpr;
			canvas.style.width = rect.width + 'px';
			canvas.style.height = rect.height + 'px';
			if ( ctx2d ) {
				ctx2d.setTransform( dpr, 0, 0, dpr, 0, 0 );
			}
		}

		function setStatus( state, label ) {
			if ( statusDot ) {
				statusDot.setAttribute( 'data-state', state );
			}
			if ( statusLabel ) {
				statusLabel.textContent = label;
			}
		}

		function updateTrack( artist, title ) {
			if ( artistEl ) {
				artistEl.textContent = artist ? artist + ' \u2013' : '';
			}
			if ( titleEl ) {
				titleEl.textContent = title || cfg.stationName;
			}
		}

		function setPlayingUI( playing ) {
			isPlaying = playing;
			if ( iconPlay && iconStop ) {
				iconPlay.hidden = playing;
				iconStop.hidden = !playing;
			}
			if ( playBtn ) {
				playBtn.setAttribute( 'aria-label', playing ? cfg.i18n.stop : cfg.i18n.play );
			}
			root.classList.toggle( 'is-playing', playing );
			if ( stage ) {
				stage.classList.toggle( 'is-playing', playing );
			}
		}

		function setDriverScale( els, scale ) {
			for ( var i = 0; i < els.length; i++ ) {
				els[ i ].style.transform = 'scale(' + scale.toFixed( 3 ) + ')';
			}
		}

		function updateRingPeak( key, rawLevel ) {
			var boosted = Math.min( 1, Math.pow( rawLevel, RING_CURVE ) * RING_GAIN );
			if ( boosted > ringPeaks[ key ] ) {
				ringPeaks[ key ] = boosted; // instant attack -- snaps straight to the hit
			} else {
				ringPeaks[ key ] = Math.max( 0, ringPeaks[ key ] - RING_DECAY ); // controlled release
			}
			return ringPeaks[ key ];
		}

		function setRingGlow( els, level ) {
			var opacity = Math.min( 1, 0.08 + level * 0.95 );
			var glowNear = level * 5;
			var glowFar = level * 16;
			var filter = level > 0.03
				? 'drop-shadow(0 0 ' + glowNear.toFixed( 1 ) + 'px currentColor) drop-shadow(0 0 ' + glowFar.toFixed( 1 ) + 'px currentColor)'
				: 'none';
			for ( var i = 0; i < els.length; i++ ) {
				els[ i ].style.opacity = opacity.toFixed( 2 );
				els[ i ].style.filter = filter;
			}
		}

		function ensureAudioGraph() {
			if ( audioCtx ) {
				return;
			}
			var AudioContextClass = window.AudioContext || window.webkitAudioContext;
			if ( !AudioContextClass || !audio ) {
				return;
			}
			try {
				audioCtx = new AudioContextClass();
				sourceNode = audioCtx.createMediaElementSource( audio );
				analyser = audioCtx.createAnalyser();
				analyser.fftSize = 128;
				analyser.smoothingTimeConstant = 0.75;
				dataArray = new Uint8Array( analyser.frequencyBinCount );
				sourceNode.connect( analyser );
				analyser.connect( audioCtx.destination );
			} catch ( e ) {
				// Web Audio unsupported or blocked; visualizer will fall back to the ambient animation.
				analyser = null;
			}
		}

		function drawBars( heights ) {
			if ( !ctx2d || !canvas ) {
				return;
			}
			var rect = root.getBoundingClientRect();
			var w = rect.width;
			var h = rect.height;
			ctx2d.clearRect( 0, 0, w, h );

			var barCount = heights.length;
			var gap = 3;
			var barWidth = ( w / barCount ) - gap;

			var gradient = ctx2d.createLinearGradient( 0, h, 0, 0 );
			gradient.addColorStop( 0, getVar( '--eter-sp-color-primary' ) );
			gradient.addColorStop( 1, getVar( '--eter-sp-color-accent' ) );

			ctx2d.fillStyle = gradient;
			ctx2d.shadowColor = getVar( '--eter-sp-color-primary' );
			ctx2d.shadowBlur = 8;

			for ( var i = 0; i < barCount; i++ ) {
				var barHeight = Math.max( 2, heights[ i ] * h );
				var x = i * ( barWidth + gap );
				var y = h - barHeight;
				var radius = Math.min( 3, barWidth / 2 );

				ctx2d.beginPath();
				if ( ctx2d.roundRect ) {
					ctx2d.roundRect( x, y, barWidth, barHeight, radius );
				} else {
					ctx2d.rect( x, y, barWidth, barHeight );
				}
				ctx2d.fill();
			}
		}

		var cssVarCache = {};
		function getVar( name ) {
			if ( !cssVarCache[ name ] ) {
				cssVarCache[ name ] = getComputedStyle( root ).getPropertyValue( name ).trim() || '#00e5ff';
			}
			return cssVarCache[ name ];
		}

		function visualizerTick() {
			if ( !isPlaying ) {
				return;
			}

			var barCount = 40;
			var heights = new Array( barCount );

			var realHeights = null;
			var allZero = true;

			if ( analyser ) {
				analyser.getByteFrequencyData( dataArray );

				realHeights = new Array( barCount );
				var step = Math.floor( dataArray.length / barCount ) || 1;

				for ( var i = 0; i < barCount; i++ ) {
					var idx = i * step;
					var v = dataArray[ idx ] || 0;
					if ( v > 0 ) {
						allZero = false;
					}
					realHeights[ i ] = v / 255;
				}
			}

			// Don't start judging silence until playback has actually
			// begun -- a live stream can take a second or more to start
			// producing decoded audio, and counting that normal startup
			// buffering as "silence" would trigger a false fallback even
			// on a perfectly working stream.
			if ( analyser && hasStartedPlaying ) {
				if ( allZero ) {
					realDataZeroFrames++;
					realDataNonZeroFrames = 0;
				} else {
					realDataZeroFrames = 0;
					realDataNonZeroFrames++;
				}

				if ( !usingFallbackVisual ) {
					// A few seconds of nothing but silence is most likely a
					// CORS-tainted stream (cross-origin without
					// Access-Control-Allow-Origin), or the volume being
					// turned all the way down. Either way, fall back to an
					// ambient animation instead of showing a flat line.
					if ( realDataZeroFrames > 240 ) {
						usingFallbackVisual = true;
						if ( window.console && window.console.info ) {
							window.console.info( '[Éter stream player] The spectrum analyser is getting no audio data, so switching to the ambient fallback animation. This usually means the stream is cross-origin without CORS headers, the volume is turned down, or something in a reverse proxy is altering the audio in a way the Web Audio API can\'t decode. See the plugin readme (Stream player) for details.' );
						}
					}
				} else if ( realDataNonZeroFrames > 30 ) {
					// Real data is flowing again (e.g. volume turned back
					// up) -- switch back automatically instead of requiring
					// a manual stop/play to notice.
					usingFallbackVisual = false;
					realDataZeroFrames = 0;
				}
			}

			if ( realHeights && !usingFallbackVisual ) {
				heights = realHeights;
			} else {
				fallbackPhase += prefersReducedMotion ? 0.02 : 0.09;
				for ( var j = 0; j < barCount; j++ ) {
					var wave = Math.sin( fallbackPhase + j * 0.5 ) * 0.5 + 0.5;
					var wave2 = Math.sin( fallbackPhase * 1.7 + j * 0.3 ) * 0.5 + 0.5;
					heights[ j ] = 0.15 + ( wave * 0.5 + wave2 * 0.35 ) * 0.6;
				}
			}

			// Pulse the speaker cones, and light up their rings, using the
			// same bar data: the first ~15% of bars are the lowest
			// frequencies (bass, drives the woofer/green ring), the next
			// third or so covers mids (yellow ring), and the rest is
			// treble (tweeter/red ring).
			if ( wooferEls.length || midEls.length || bassRingEls.length ) {
				var bassSlice = Math.max( 1, Math.round( barCount * 0.15 ) );
				var midStart = bassSlice;
				var midEnd = Math.round( barCount * 0.5 );
				var trebleStart = midEnd;
				var bassSum = 0, midSum = 0, trebleSum = 0, k;

				for ( k = 0; k < bassSlice; k++ ) {
					bassSum += heights[ k ];
				}
				for ( k = midStart; k < midEnd; k++ ) {
					midSum += heights[ k ];
				}
				for ( k = trebleStart; k < barCount; k++ ) {
					trebleSum += heights[ k ];
				}

				var bassLevel = bassSum / bassSlice;
				var midLevel = midSum / Math.max( 1, midEnd - midStart );
				var trebleLevel = trebleSum / Math.max( 1, barCount - trebleStart );

				setDriverScale( wooferEls, 1 + bassLevel * 0.09 );
				setDriverScale( midEls, 1 + midLevel * 0.06 );

				setRingGlow( bassRingEls, updateRingPeak( 'bass', bassLevel ) );
				setRingGlow( midRingEls, updateRingPeak( 'mid', midLevel ) );
				setRingGlow( trebleRingEls, updateRingPeak( 'treble', trebleLevel ) );
			}

			drawBars( heights );

			rafId = window.requestAnimationFrame( visualizerTick );
		}

		function stopVisualizer() {
			if ( rafId ) {
				window.cancelAnimationFrame( rafId );
				rafId = null;
			}
			if ( ctx2d && canvas ) {
				var rect = root.getBoundingClientRect();
				ctx2d.clearRect( 0, 0, rect.width, rect.height );
			}
			setDriverScale( wooferEls, 1 );
			setDriverScale( midEls, 1 );
			ringPeaks.bass = 0;
			ringPeaks.mid = 0;
			ringPeaks.treble = 0;
			setRingGlow( bassRingEls, 0 );
			setRingGlow( midRingEls, 0 );
			setRingGlow( trebleRingEls, 0 );
		}

		function play() {
			isConnecting = true;
			setStatus( 'connecting', cfg.i18n.connecting );

			if ( !audio ) {
				audio = new Audio();
				audio.crossOrigin = 'anonymous';
				audio.preload = 'none';
				audio.volume = ( volumeSlider ? parseInt( volumeSlider.value, 10 ) : 80 ) / 100;

				audio.addEventListener( 'error', function () {
					isConnecting = false;
					setStatus( 'offline', cfg.i18n.error );
					setPlayingUI( false );
					stopVisualizer();
				} );

				audio.addEventListener( 'waiting', function () {
					isConnecting = true;
					setStatus( 'connecting', cfg.i18n.connecting );
				} );

				audio.addEventListener( 'playing', function () {
					hasStartedPlaying = true;
					isConnecting = false;
					if ( isOnline ) {
						setStatus( 'live', cfg.i18n.live );
					}
				} );
			}

			// Cache-bust so we always reconnect to the live edge of the stream
			// rather than resuming a stale buffered connection.
			var sep = cfg.streamUrl.indexOf( '?' ) === -1 ? '?' : '&';
			audio.src = cfg.streamUrl + sep + '_=' + Date.now();

			var playPromise = audio.play();
			if ( playPromise && playPromise.catch ) {
				playPromise.catch( function () {
					setStatus( 'offline', cfg.i18n.error );
					setPlayingUI( false );
				} );
			}

			ensureAudioGraph();
			if ( audioCtx && audioCtx.state === 'suspended' ) {
				audioCtx.resume();
			}

			setPlayingUI( true );
			hasStartedPlaying = false;
			realDataZeroFrames = 0;
			realDataNonZeroFrames = 0;
			usingFallbackVisual = false;
			visualizerTick();
		}

		function stop() {
			if ( audio ) {
				audio.pause();
				audio.removeAttribute( 'src' );
				audio.load();
			}
			hasStartedPlaying = false;
			isConnecting = false;
			setPlayingUI( false );
			stopVisualizer();
		}

		if ( playBtn ) {
			playBtn.addEventListener( 'click', function () {
				if ( isPlaying ) {
					stop();
				} else {
					play();
				}
			} );
		}

		if ( popoutBtn ) {
			popoutBtn.addEventListener( 'click', function () {
				if ( !cfg.popoutUrl ) {
					return;
				}
				// A fixed window name means clicking again just refocuses
				// the existing popout instead of opening a duplicate.
				var popout = window.open(
					cfg.popoutUrl,
					'eter_popout_player',
					'width=440,height=200,resizable=yes,scrollbars=no,status=no,toolbar=no,menubar=no,location=no'
				);
				if ( popout ) {
					popout.focus();
				}
			} );
		}

		if ( volumeSlider ) {
			volumeSlider.addEventListener( 'input', function () {
				var vol = parseInt( volumeSlider.value, 10 );
				if ( audio ) {
					audio.volume = vol / 100;
				}
				if ( window.localStorage ) {
					window.localStorage.setItem( 'eterStreamVolume', String( vol ) );
				}
			} );
		}

		function handleResize() {
			resizeCanvas();
			matchSpeakerHeight();
		}

		window.addEventListener( 'resize', handleResize );
		handleResize();

		// Catch height changes that aren't triggered by a window resize --
		// e.g. web fonts finishing their load and reflowing the track text.
		if ( window.ResizeObserver ) {
			var ro = new ResizeObserver( function () {
				matchSpeakerHeight();
			} );
			ro.observe( root );
		}

		function pollNowPlaying() {
			if ( document.hidden ) {
				return;
			}
			fetch( cfg.rest + 'stream', { credentials: 'same-origin', cache: 'no-store' } )
				.then( function ( response ) {
					return response.json();
				} )
				.then( function ( data ) {
					isOnline = !!data.online;
					updateTrack( isOnline ? data.artist : '', isOnline ? data.title : cfg.offlineText );

					// Don't let a poll that lands mid-connect stomp on the
					// deterministic Connecting -> Live sequence driven by
					// the audio element's own events.
					if ( isConnecting ) {
						return;
					}

					if ( isOnline ) {
						setStatus( isPlaying ? 'live' : 'online', cfg.i18n.live );
					} else {
						setStatus( 'offline', cfg.i18n.offline );
					}
				} )
				.catch( function () {
					// Silently keep the last known state; try again next poll.
				} );
		}

		document.addEventListener( 'visibilitychange', function () {
			if ( !document.hidden ) {
				pollNowPlaying();
			}
		} );

		pollNowPlaying();
		window.setInterval( pollNowPlaying, cfg.pollInterval || 15000 );
	}

	function init() {
		var players = document.querySelectorAll( '.eter-sp-player:not(.eter-sp-unconfigured)' );
		for ( var i = 0; i < players.length; i++ ) {
			initPlayer( players[ i ] );
		}
	}

	if ( document.readyState === 'loading' ) {
		document.addEventListener( 'DOMContentLoaded', init );
	} else {
		init();
	}
})();
