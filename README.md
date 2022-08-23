# tr181-dns

To see the many private parameters with ubus-cli do:
```
ubus-cli
> private = true
```

## configuration

### DNS Controller

By default mod-dns-uci is used. This means tr181-dns will use OpenWRT's UCI to configure Dnsmasq as DNS daemon.

#### Dnsmasq

This is the default, no configuration needed. Module mod-dns-uci does not support failover!

#### Other

To use another DNS controller, modify the definition ODL files to have this:

```
DNS.SupportedDNSControllers = "mod-dns-uci,<name of other module>";
DNS.DNSController = "<name of other module>";
```

Stop tr181-dns, remove the persistent ODL file, start tr181-dns.

### Failover Controller

A failover controller is optional. The DNS controller needs to be able to detect server failures and report them with the core's "server_failure()". With this information the module can call the core's "reconfigure()" to use other DNS servers for a while.

To support failover, modify the definition ODL files to have this:

```
%config {
    modules.failover-controller = "mod-dns-failover";
}

# optional parameter Tag can give the failover algorithm extra information about the instance
DNS.Relay.Forwarding.{i}.Tag = "";
```

Parameter DNS.Relay.Forwarding.{i}.State is added for failover to report what it is doing with the instances. E.g. Used, Error, Standby.

## module contracts

### DNSController
```
# the core calls this method when the server configuration has changed
- reconfigure()
  - [in] args as htable
    - key 'debug' as bool
    - key 'servers' as htable
      - key '<server N>' as htable
          - name
          - server
          - interface
          - enable
          - <extra optional instance info>
  - [out] ret

# the core calls this method when the 'DNS.Relay.Enable' changes
- enable-changed()
  - [in] args as bool
  - [out] ret

# optional read handlers, see the core's event-loop-add-fd()
- <read handler name>()
  - [in] args as htable
    - key 'fd' as fd_t
    - key 'handler' as string == the function that will be called when the fd is ready for reading
  - [out] ret
```

### FailoverController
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
          - tag
  - [out] ret

# the core calls this method when the DNS controller reports a server failure
- server-failure()
  - [in] args
  - [out] ret
```

### core (self)
```
# the DNSController should use this method to report status updates
- reconfigure-result()
  - [in] args as htable
    - key 'server' as string (Enable / Disable / Error) == the status of 'DNS.Relay.'
    - key 'servers' as htable
      - key '<name N>' as string (Enable / Disable / Error) == the status of 'DNS.Relay.Forwarding.[Alias == name].'
  - [out] ret

# the DNSController should use this method to report server failures
- server-failure()
  - [in] args
  - [out] ret

# the DNSController should use this method to add a file descriptor to tr181-dns's event loop.
- event-loop-add-fd()
  - [in] args as htable
    - key 'fd' as fd_t
    - key 'handler' as string == the function that will be called when the fd is ready for reading
  - [out] ret

# the FailoverController should use this method when a different server configuration is needed
- reconfigure()
  - [in] args as htable
    - key 'server' as string (Enable / Disable / Error) == the status of 'DNS.Relay.'
    - key 'servers' as htable
      - key '<name N>' as string (Enable / Disable / Error) == the status of 'DNS.Relay.Forwarding.[Alias == name].'
  - [out] ret

# the FailoverController should use this method to update the State parameter
- server-state-changed()
  - [in] args as htable
    - key '<name N>' as string ==  the state of 'DNS.Relay.Forwarding.[Alias == name].'
  - [out] ret
```

## Debugging tests with gdb
```
# to avoid:
# Program terminated with signal SIGALRM, Alarm clock.
# The program no longer exists.

# do (once at breakpoint):
(gdb) handle SIGALRM ignore

# undo:
(gdb) handle SIGALRM pass
```