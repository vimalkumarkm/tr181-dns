# tr181-dns

## module interface

### DNSController
```
# the core calls this method when the 'DNS.Relay.Forwarding.' data model changes
- reconfigure()
  - [in] args as list of htables
    - list item
      - name
      - server
      - interface
      - enable
  - [out] ret

# the core calls this method when the 'DNS.Relay.Enable' changes
- enable-changed()
  - [in] args as bool
  - [out] ret
```

### self (core)
```
# the DNSController should use this method to update 'DNS.Relay.Forwarding.[Alias == name].Status'
- reconfigure-result()
  - [in] args as htable of strings
    - <name1> : <status1>
    - <name2> : <status2>
    - ...
  - [out] ret
```
