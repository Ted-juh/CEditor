// Forger's page (forger.html): the one-component designer, in the program CE/forger builds.
import { mount } from 'svelte';
// The editor's faces and a panel's, as CONspire's page loads them (src/main.js).
import '../assets/fonts/webFonts.css';
import '../assets/fonts/panelFonts.css';
import Forger from './Forger.svelte';
import { wireFontOutlineSources } from '../CE_Application/stores/fontOutlineSources.js';
import { installSharedWriteDiagnostics } from '../CE_Application/utils/sharedWriteDiagnostics.js';

installSharedWriteDiagnostics();
wireFontOutlineSources();

mount(Forger, { target: document.getElementById('app') });
