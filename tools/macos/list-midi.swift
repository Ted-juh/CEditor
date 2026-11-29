// Read-only endpoint inventory: swift tools/macos/list-midi.swift
import Foundation
import CoreMIDI

func property(_ object: MIDIObjectRef, _ key: CFString) -> String {
    var value: Unmanaged<CFString>?
    guard MIDIObjectGetStringProperty(object, key, &value) == noErr,
          let text = value?.takeRetainedValue() else { return "" }
    return text as String
}
func endpoint(_ reference: MIDIEndpointRef, _ label: String) {
    var id: Int32 = 0
    MIDIObjectGetIntegerProperty(reference, kMIDIPropertyUniqueID, &id)
    print("    \(label): \(property(reference, kMIDIPropertyName)) [id=\(id)]")
}
for d in 0..<MIDIGetNumberOfDevices() {
    let device = MIDIGetDevice(d)
    print("Device \(d): \(property(device, kMIDIPropertyName)); model=\(property(device, kMIDIPropertyModel)); maker=\(property(device, kMIDIPropertyManufacturer))")
    for e in 0..<MIDIDeviceGetNumberOfEntities(device) {
        let entity = MIDIDeviceGetEntity(device, e)
        print("  Entity \(e): \(property(entity, kMIDIPropertyName))")
        for s in 0..<MIDIEntityGetNumberOfSources(entity) { endpoint(MIDIEntityGetSource(entity, s), "source \(s)") }
        for t in 0..<MIDIEntityGetNumberOfDestinations(entity) { endpoint(MIDIEntityGetDestination(entity, t), "destination \(t)") }
    }
}
