# tr181-dns

## module interface

### DNSController
```
# the core calls this method when the 'DNS.Relay.Forwarding.' data model changes
- reconfigure()
  - [in] args as htable
    - key 'debug' as bool
    - key 'servers' as htable
      - key '<server N>' as htable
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
# the DNSController should use this method to report status updates
- reconfigure-result()
  - [in] args as htable
    - key 'server' as string (Enable / Disable / Error) == the status of 'DNS.Relay.'
    - key 'servers' as htable
      - key '<name N>' as string (Enable / Disable / Error) == the status of 'DNS.Relay.Forwarding.[Alias == name].'
  - [out] ret
```
