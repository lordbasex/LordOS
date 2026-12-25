// catalogs.js — the imager's texts in the desktop app: the same catalogs LordOS ships
// (assets/locales/<lang>/), so both apps say the same thing in the same languages.
import enImager from '../../../assets/locales/en/imager.json';
import esImager from '../../../assets/locales/es/imager.json';
import ptImager from '../../../assets/locales/pt/imager.json';
import frImager from '../../../assets/locales/fr/imager.json';
import itImager from '../../../assets/locales/it/imager.json';
import esESImager from '../../../assets/locales/es-ES/imager.json';
import enErrors from '../../../assets/locales/en/errors.json';
import esErrors from '../../../assets/locales/es/errors.json';
import ptErrors from '../../../assets/locales/pt/errors.json';
import frErrors from '../../../assets/locales/fr/errors.json';
import itErrors from '../../../assets/locales/it/errors.json';
import esESErrors from '../../../assets/locales/es-ES/errors.json';
import enStatus from '../../../assets/locales/en/status.json';
import esStatus from '../../../assets/locales/es/status.json';
import ptStatus from '../../../assets/locales/pt/status.json';
import frStatus from '../../../assets/locales/fr/status.json';
import itStatus from '../../../assets/locales/it/status.json';
import esESStatus from '../../../assets/locales/es-ES/status.json';
import enMascot from '../../../assets/locales/en/mascot.json';
import esMascot from '../../../assets/locales/es/mascot.json';
import ptMascot from '../../../assets/locales/pt/mascot.json';
import frMascot from '../../../assets/locales/fr/mascot.json';
import itMascot from '../../../assets/locales/it/mascot.json';
import esESMascot from '../../../assets/locales/es-ES/mascot.json';
import enCountries from '../../../assets/locales/en/countries.json';
import esCountries from '../../../assets/locales/es/countries.json';
import ptCountries from '../../../assets/locales/pt/countries.json';
import frCountries from '../../../assets/locales/fr/countries.json';
import itCountries from '../../../assets/locales/it/countries.json';
import esESCountries from '../../../assets/locales/es-ES/countries.json';
import enShell from '../../../assets/locales/en/shell.json';
import esShell from '../../../assets/locales/es/shell.json';
import ptShell from '../../../assets/locales/pt/shell.json';
import frShell from '../../../assets/locales/fr/shell.json';
import itShell from '../../../assets/locales/it/shell.json';
import esESShell from '../../../assets/locales/es-ES/shell.json';
import enApps from '../../../assets/locales/en/apps.json';
import esApps from '../../../assets/locales/es/apps.json';
import ptApps from '../../../assets/locales/pt/apps.json';
import frApps from '../../../assets/locales/fr/apps.json';
import itApps from '../../../assets/locales/it/apps.json';
import esESApps from '../../../assets/locales/es-ES/apps.json';
import enFiles from '../../../assets/locales/en/files.json';
import esFiles from '../../../assets/locales/es/files.json';
import ptFiles from '../../../assets/locales/pt/files.json';
import frFiles from '../../../assets/locales/fr/files.json';
import itFiles from '../../../assets/locales/it/files.json';
import esESFiles from '../../../assets/locales/es-ES/files.json';

// of these, only what the imager says
const only = (s, ...keys) => Object.fromEntries(keys.map((k) => [k, s[k]]));
// shell.json: only the wallpaper names are used here
const walls = (s) => Object.fromEntries(Object.entries(s).filter(([k]) => k.startsWith('wallpaper.')));

export const catalogs = {
  en: { imager: enImager, errors: enErrors, status: enStatus, mascot: enMascot, countries: enCountries, shell: walls(enShell), apps: only(enApps, 'imager'), files: only(enFiles, 'info.calculating') },
  es: { imager: esImager, errors: esErrors, status: esStatus, mascot: esMascot, countries: esCountries, shell: walls(esShell), apps: only(esApps, 'imager'), files: only(esFiles, 'info.calculating') },
  pt: { imager: ptImager, errors: ptErrors, status: ptStatus, mascot: ptMascot, countries: ptCountries, shell: walls(ptShell), apps: only(ptApps, 'imager'), files: only(ptFiles, 'info.calculating') },
  fr: { imager: frImager, errors: frErrors, status: frStatus, mascot: frMascot, countries: frCountries, shell: walls(frShell), apps: only(frApps, 'imager'), files: only(frFiles, 'info.calculating') },
  it: { imager: itImager, errors: itErrors, status: itStatus, mascot: itMascot, countries: itCountries, shell: walls(itShell), apps: only(itApps, 'imager'), files: only(itFiles, 'info.calculating') },
  'es-ES': { imager: esESImager, errors: esESErrors, status: esESStatus, mascot: esESMascot, countries: esESCountries, shell: walls(esESShell), apps: only(esESApps, 'imager'), files: only(esESFiles, 'info.calculating') },
};
