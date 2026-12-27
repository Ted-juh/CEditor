import { setDevicePanelPreview } from '../stores/deviceProfileSession.js';
import {
  queueDeviceParameterPanelPreviewSync,
  syncDeviceRuntimeStateToPanelPreview,
} from './deviceBindingSync.js';

export function wireDevicePanelPreview() {
  setDevicePanelPreview({
    queueParameter: queueDeviceParameterPanelPreviewSync,
    syncRuntimeState: syncDeviceRuntimeStateToPanelPreview,
  });
}
