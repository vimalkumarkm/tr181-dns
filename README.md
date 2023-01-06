[[_TOC_]]

# tr181-dns

The DNS manager with tr181 data model. Supports different DNS resolvers with the Ambiorix libamxm library.

## configuration

>>>
Most of these configuration will require a restart of the plugin to be applied. Keep in mind the reboot persistency file located at `/etc/config/tr181-dns/odl/tr181-dns.odl`.
>>>

### Prefix for non standardized tr181 data model objects/parameters
Public non standardized objects and parameters must have a vondor prefix. This prefix is configurable in ODL:
```
%config {
    prefix_ = "X_PRPL-COM_";
}
```

All other non standardized objects and parameters will have ODL attribute `%protected`. They will be hidden and can be viewed with ubus-cli like this:
```
ubus-cli
> protected
> DNS.?
```

### DNS Controller

By default `mod-dns-uci` is used. [README](mod-dns-uci/README.md)<br>
<br>
The DNS controller is configurable in ODL:
```
DNS.SupportedDNSControllers = "mod-dns-uci,<name of other module>";
DNS.DNSController = "<name of other module>";
```

### Failover Controller

A failover controller is optional. The DNS controller needs to be able to detect and report server failures. The failover controller can be configured in ODL:

```
%config {
    modules.failover-controller = "mod-dns-failover";
}
```

Parameter `DNS.Relay.Forwarding.i.Tag` can give the failover algorithm extra information about the server.<br>
<br>
Parameter `DNS.Relay.Forwarding.i.State` can be used by the failover algorithm to report what it is doing with the server. E.g. Used, Error, Standby.

### Firewall controller

The plugin uses `mod-fw-amx` to open and close DNS ports.

## compile + (unit)tests + install 
```
# compile
make

# run tests
make test

# install
sudo make install
```